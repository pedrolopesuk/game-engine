#include "engine/scene/scene.hpp"
#include "engine/scene/arena.hpp"
#include "engine/scene/builtin-shapes.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/versioned-document.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

namespace fps::scene {
namespace {

[[noreturn]] void fail(const std::string &reason) {
    throw std::runtime_error("scene document invalid: " + reason);
}

bool finite(const core::Vec3 &v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool validName(const std::string &name) {
    return !name.empty() && name.size() <= 64 && name.find_first_of(" \t\r\n") == std::string::npos;
}

void validateAsset(const std::string &asset, const char *extension) {
    if (asset.empty())
        return;
    const std::filesystem::path path(asset);
    if (asset.size() > 256 || path.has_root_path() || path.extension() != extension ||
        asset.find_first_of("\r\n\\") != std::string::npos)
        fail(std::string("asset must be a relative ") + extension + " reference");
    for (const auto &part : path)
        if (part == "..")
            fail("mesh asset path outside project root");
}

// Built-in shape ids (ADR 0040) or a project .fpsmesh; unknown "builtin:" names are rejected.
void validateMeshAsset(const std::string &asset) {
    if (isBuiltinMeshReference(asset)) {
        if (!builtinShapeFromReference(asset))
            fail("unknown built-in mesh '" + asset +
                 "' (expected builtin:cube, sphere, cylinder, capsule or plane)");
        return;
    }
    validateAsset(asset, ".fpsmesh");
}

void validateTextureAsset(const std::string &asset) {
    if (asset.empty())
        return;
    const auto extension = std::filesystem::path(asset).extension().string();
    if (extension == ".bmp" || extension == ".png" || extension == ".jpg" || extension == ".jpeg") {
        validateAsset(asset, extension.c_str());
        return;
    }
    fail("texture asset must be a relative BMP, PNG or JPEG reference");
}

void validateGameObjectOverrides(const GameObjectOverrides &overrides) {
    if (const char *field = overrides.collider.error())
        fail(std::string("collider instance override ") + field + " is out of range");
    if (!overrides.weapon)
        return;
    const auto &weapon = *overrides.weapon;
    const auto validNumber = [](const std::optional<float> &value, float minimum, float maximum) {
        return !value || (std::isfinite(*value) && *value >= minimum && *value <= maximum);
    };
    if (!validNumber(weapon.damage, std::numeric_limits<float>::min(), 1000) ||
        !validNumber(weapon.fireInterval, std::numeric_limits<float>::min(), 10) ||
        (weapon.magazine && (*weapon.magazine <= 0 || *weapon.magazine > 100000)) ||
        (weapon.reserve && (*weapon.reserve < 0 || *weapon.reserve > 100000)) ||
        !validNumber(weapon.reloadSeconds, std::numeric_limits<float>::min(), 60) ||
        !validNumber(weapon.range, std::numeric_limits<float>::min(), 1000))
        fail("weapon instance overrides are outside supported finite ranges");
}

std::string migrateSceneBody(std::string_view body, std::uint32_t fromVersion) {
    std::istringstream input{std::string(body)};
    std::ostringstream output;
    std::string line;
    std::string meshLine;
    std::string legacyMaterial;
    bool sawLegacyPostProcess = false;
    while (std::getline(input, line)) {
        if (fromVersion == 20 && line.rfind("world-post ", 0) == 0) {
            std::istringstream fields(line);
            std::string keyword;
            float exposure = 0, contrast = 0, saturation = 0, vignette = 0;
            std::uint32_t tonemapper = 0;
            int fxaa = 1;
            if (!(fields >> keyword >> exposure >> tonemapper >> contrast >> saturation >>
                  vignette) ||
                keyword != "world-post")
                fail("cannot migrate malformed version-20 world-post settings");
            fields >> std::ws;
            if (!fields.eof() &&
                (!(fields >> fxaa) || (fxaa != 0 && fxaa != 1) || !(fields >> std::ws).eof()))
                fail("cannot migrate malformed version-20 world-post anti-aliasing flag");
            output << "migrated-post-process " << exposure << ' ' << tonemapper << ' ' << contrast
                   << ' ' << saturation << ' ' << vignette << ' ' << fxaa << '\n';
            sawLegacyPostProcess = true;
            continue;
        }
        if (fromVersion == 13 && line.rfind("collider ", 0) == 0) {
            // ADR 0048: the numeric surface id (9th token) becomes a physical-material record.
            std::istringstream fields(line);
            std::vector<std::string> tokens;
            for (std::string token; fields >> token;)
                tokens.push_back(token);
            if (tokens.size() < 9)
                fail("cannot migrate a version-13 collider line without a surface id");
            std::uint32_t surface = 0;
            try {
                surface = static_cast<std::uint32_t>(std::stoul(tokens[8]));
            } catch (const std::exception &) {
                fail("cannot migrate a malformed version-13 collider surface id");
            }
            legacyMaterial = legacySurfaceMaterialPath(surface);
            tokens.erase(tokens.begin() + 8);
            line.clear();
            for (const auto &token : tokens)
                line += (line.empty() ? "" : " ") + token;
        }
        if (fromVersion == 13 && line.rfind("destructible 1", 0) == 0) {
            // ADR 0047 inline tuning becomes a preset reference plus a health scale.
            std::istringstream fields(line);
            std::string keyword;
            int present = 0, enabled = 0, material = 0;
            float health = 0;
            if (!(fields >> keyword >> present >> enabled >> material >> health))
                fail("cannot migrate a malformed version-13 destructible line");
            std::ostringstream migrated;
            migrated.imbue(std::locale::classic());
            migrated << std::setprecision(std::numeric_limits<float>::max_digits10)
                     << "destructible 1 " << enabled << ' '
                     << std::quoted(legacyDestructionPresetPath(material)) << ' '
                     << std::clamp(health / legacyDestructionHealth(material), .01f, 100.f)
                     << " 0 0";
            line = migrated.str();
        }
        if (fromVersion == 16 && line.rfind("light 1 ", 0) == 0) {
            // ADR 0051: default shadow bias/slope bias, not the atmosphere sun, captured sky
            // source and the default lower hemisphere colour.
            const auto end = line.find_last_not_of(" \t\r");
            line = line.substr(0, end + 1) + " 0.5 0.5 0 0 0.07 0.065 0.055";
        }
        if (fromVersion == 17 && line.rfind("light 1 ", 0) == 0) {
            // ADR 0053: the default cascaded shadow map settings of a Directional Light.
            const auto end = line.find_last_not_of(" \t\r");
            line = line.substr(0, end + 1) + " 80 3 3 0.1";
        }
        if (fromVersion == 1 && line.rfind("transform ", 0) == 0)
            line += " 0 0 0";
        if (fromVersion == 7 && line.rfind("collider ", 0) == 0) {
            // Default physics material and channels: world layer, responds to every channel.
            const auto end = line.find_last_not_of(" \t\r");
            line = line.substr(0, end + 1) + " 0.2 0 0 1 4294967295";
        }
        if (fromVersion == 8 && line.rfind("collider ", 0) == 0) {
            // Automatic mass, engine default damping, gravity enabled (ADR 0038).
            const auto end = line.find_last_not_of(" \t\r");
            line = line.substr(0, end + 1) + " 0 0.05 0.05 1";
        }
        if (fromVersion == 9 && line.rfind("collider ", 0) == 0) {
            // No air drag, no initial velocity (ADR 0039). The world-physics record is optional.
            const auto end = line.find_last_not_of(" \t\r");
            line = line.substr(0, end + 1) + " 0 0 0 0";
        }
        if (line.rfind("mesh ", 0) == 0)
            meshLine = line;
        const auto recordEnd = line.find_last_not_of(" \t\r");
        if (recordEnd != std::string::npos && line.substr(0, recordEnd + 1) == "end") {
            if (fromVersion == 2) {
                std::istringstream mesh(meshLine);
                std::string keyword;
                int visible = 0;
                std::array<float, 4> tint{};
                float tiling = 0;
                std::uint32_t target = 0;
                if (!(mesh >> keyword >> visible >> tint[0] >> tint[1] >> tint[2] >> tint[3] >>
                      tiling >> target) ||
                    keyword != "mesh")
                    fail("cannot migrate version-2 collider target from malformed mesh line");
                output << "collider " << static_cast<int>(ColliderShape::Box) << ' '
                       << static_cast<int>(ColliderMotion::Static) << " 1 1 " << target << '\n';
            }
            if (fromVersion == 3)
                output << "parent 0\n";
            if (fromVersion == 4)
                output << "asset \"\"\n";
            if (fromVersion == 5)
                output << "texture \"\"\n";
            if (fromVersion == 6)
                output << "gameobject \"\"\nweapon-overrides 0\n";
            if (fromVersion == 10)
                output << "editor 0\n"; // Not solid in editor (ADR 0041).
            if (fromVersion == 12)
                output << "destructible 0\n"; // No instance destruction override (ADR 0047).
            if (fromVersion == 13) {
                output << "explosive 0\nphysical-material " << std::quoted(legacyMaterial) << '\n';
                legacyMaterial.clear();
            }
            if (fromVersion == 14)
                output << "collider-overrides 0\n"; // Inherit every collider field (ADR 0049).
            if (fromVersion == 15)
                output << "light 0\naudio 0\n"; // Inherit the Blueprint's (ADR 0050).
            if (fromVersion == 19)
                output << "player-start 0\n"; // New actor marker (ADR 0057).
            if (fromVersion == 20)
                output << "post-process-volume 0\n"; // Component record (ADR 0058).
            meshLine.clear();
        }
        if (fromVersion == 21 && line.rfind("player-start ", 0) == 0)
            line += " -1"; // Any team (ADR 0065).
        output << line << '\n';
        if (fromVersion == 18 && line.rfind("texture ", 0) == 0)
            output << "material \"\"\n"; // Engine default material (ADR 0054).
    }
    if (input.bad())
        fail("scene migration could not read document body");
    if (fromVersion == 20 && !sawLegacyPostProcess)
        output << "migrated-post-process 1 2 1.08 1 0 1\n";
    return output.str();
}

std::optional<PostProcessVolumeComponent> parsePostProcessVolume(const std::string &line) {
    std::istringstream input(line);
    input.imbue(std::locale::classic());
    std::string keyword;
    int present = 0;
    if (!(input >> keyword >> present) || keyword != "post-process-volume" ||
        (present != 0 && present != 1))
        fail("malformed post-process-volume line");
    if (present == 0) {
        if (!(input >> std::ws).eof())
            fail("unexpected trailing data in post-process-volume line");
        return std::nullopt;
    }
    PostProcessVolumeComponent value;
    int mode = 0, enabled = 0;
    if (!(input >> mode >> enabled >> value.priority >> value.blendRadius >> value.blendWeight >>
          value.overrides >> value.exposure >> value.tonemapper >> value.contrast >>
          value.saturation >> value.vignette) ||
        !(input >> std::ws).eof() || mode < 0 || mode > 1 || (enabled != 0 && enabled != 1))
        fail("malformed post-process-volume values");
    value.mode = static_cast<PostProcessVolumeMode>(mode);
    value.enabled = enabled == 1;
    if (const char *field = postProcessVolumeError(value))
        fail(std::string("post-process-volume ") + field + " is out of range");
    return value;
}

// `collider-overrides 0` or `collider-overrides <fields> <17 normalized collider values>`.
ColliderComponentOverrides parseColliderOverrides(const std::string &line) {
    std::istringstream input(line);
    input.imbue(std::locale::classic());
    std::string keyword;
    ColliderComponentOverrides result;
    if (!(input >> keyword >> result.fields) || keyword != "collider-overrides")
        fail("malformed collider-overrides line");
    if (result.fields != 0) {
        auto &c = result.values;
        int shape = 0, motion = 0, collision = 0, query = 0, gravity = 0;
        if (!(input >> shape >> motion >> collision >> query >> c.layer >> c.mask >> c.friction >>
              c.restitution >> std::quoted(c.physicalMaterial) >> c.massKg >> c.linearDamping >>
              c.angularDamping >> gravity >> c.dragCoefficient >> c.initialVelocityX >>
              c.initialVelocityY >> c.initialVelocityZ) ||
            shape < 0 || shape > 255 || motion < 0 || motion > 255 ||
            (collision != 0 && collision != 1) || (query != 0 && query != 1) ||
            (gravity != 0 && gravity != 1))
            fail("malformed collider-overrides values");
        c.shape = static_cast<ColliderShape>(shape);
        c.motion = static_cast<ColliderMotion>(motion);
        c.collisionEnabled = collision == 1;
        c.queryEnabled = query == 1;
        c.enableGravity = gravity == 1;
    }
    if (!(input >> std::ws).eof())
        fail("unexpected trailing data in collider-overrides");
    if (const char *field = result.error())
        fail(std::string("collider instance override ") + field + " is out of range");
    result.normalize();
    return result;
}

// `destructible 0` or `destructible 1 <enabled> "<preset>" <health-scale> <anchor> <cell-size>`.
std::optional<DestructibleComponent> parseDestructible(const std::string &line) {
    std::istringstream input(line);
    input.imbue(std::locale::classic());
    std::string keyword;
    int present = 0;
    if (!(input >> keyword >> present) || keyword != "destructible" ||
        (present != 0 && present != 1))
        fail("malformed destructible line: expected 'destructible 0' or 'destructible 1 ...'");
    if (present == 0) {
        if (!(input >> std::ws).eof())
            fail("unexpected trailing data in destructible line");
        return std::nullopt;
    }
    DestructibleComponent value;
    int enabled = 0, anchor = 0;
    if (!(input >> enabled >> std::quoted(value.preset) >> value.healthScale >> anchor >>
          value.cellSize) ||
        !(input >> std::ws).eof() || (enabled != 0 && enabled != 1) || anchor < 0 ||
        anchor > static_cast<int>(DestructibleAnchor::Free))
        fail("malformed destructible line");
    value.enabled = enabled == 1;
    value.anchor = static_cast<DestructibleAnchor>(anchor);
    if (const char *field = destructibleError(value))
        fail(std::string("destructible ") + field + " is out of range");
    return value;
}

// `explosive 0` or `explosive 1 <enabled> <radius> <damage> <falloff> <impulse> <delay>
// "<effect>" "<sound>" <shake>` (ADR 0048).
std::optional<ExplosiveComponent> parseExplosive(const std::string &line) {
    std::istringstream input(line);
    input.imbue(std::locale::classic());
    std::string keyword;
    int present = 0;
    if (!(input >> keyword >> present) || keyword != "explosive" || (present != 0 && present != 1))
        fail("malformed explosive line: expected 'explosive 0' or 'explosive 1 ...'");
    if (present == 0) {
        if (!(input >> std::ws).eof())
            fail("unexpected trailing data in explosive line");
        return std::nullopt;
    }
    ExplosiveComponent value;
    int enabled = 0;
    if (!(input >> enabled >> value.radius >> value.damage >> value.falloff >> value.impulse >>
          value.delay >> std::quoted(value.effect) >> std::quoted(value.sound) >> value.shake) ||
        !(input >> std::ws).eof() || (enabled != 0 && enabled != 1))
        fail("malformed explosive line");
    value.enabled = enabled == 1;
    if (const char *field = explosiveError(value))
        fail(std::string("explosive ") + field + " is out of range");
    return value;
}

// `light 0` or `light 1 <type> <enabled> <r> <g> <b> <intensity> <radius> <source-radius>
// <inner-cone> <outer-cone> <cast-shadows> <shadow-bias> <shadow-slope-bias> <atmosphere-sun>
// <sky-source> <lower-r> <lower-g> <lower-b> <dynamic-shadow-distance> <num-cascades>
// <cascade-distribution-exponent> <cascade-transition-fraction>` (ADR 0050, 0051, 0053).
std::optional<LightComponent> parseLight(const std::string &line) {
    std::istringstream input(line);
    input.imbue(std::locale::classic());
    std::string keyword;
    int present = 0;
    if (!(input >> keyword >> present) || keyword != "light" || (present != 0 && present != 1))
        fail("malformed light line: expected 'light 0' or 'light 1 ...'");
    if (present == 0) {
        if (!(input >> std::ws).eof())
            fail("unexpected trailing data in light line");
        return std::nullopt;
    }
    LightComponent value;
    int type = 0, enabled = 0, shadows = 0, sun = 0, source = 0;
    if (!(input >> type >> enabled >> value.color[0] >> value.color[1] >> value.color[2] >>
          value.intensity >> value.radius >> value.sourceRadius >> value.innerConeDegrees >>
          value.outerConeDegrees >> shadows >> value.shadowBias >> value.shadowSlopeBias >> sun >>
          source >> value.lowerColor[0] >> value.lowerColor[1] >> value.lowerColor[2] >>
          value.dynamicShadowDistance >> value.numCascades >> value.cascadeDistributionExponent >>
          value.cascadeTransitionFraction) ||
        !(input >> std::ws).eof() || type < 0 || type > static_cast<int>(LightType::Sky) ||
        (enabled != 0 && enabled != 1) || (shadows != 0 && shadows != 1) ||
        (sun != 0 && sun != 1) || source < 0 ||
        source > static_cast<int>(SkyLightSource::SpecifiedColor))
        fail("malformed light line");
    value.type = static_cast<LightType>(type);
    value.enabled = enabled == 1;
    value.castShadows = shadows == 1;
    value.atmosphereSun = sun == 1;
    value.skySource = static_cast<SkyLightSource>(source);
    value.color[3] = 1;
    value.lowerColor[3] = 1;
    if (const char *field = lightError(value))
        fail(std::string("light ") + field + " is out of range");
    return value;
}

// `audio 0` or `audio 1 "<wav>" <gain> <loop> <min> <max> <bus> <curve> <priority>` (ADR 0050).
std::optional<AudioEmitterComponent> parseAudio(const std::string &line) {
    std::istringstream input(line);
    input.imbue(std::locale::classic());
    std::string keyword;
    int present = 0;
    if (!(input >> keyword >> present) || keyword != "audio" || (present != 0 && present != 1))
        fail("malformed audio line: expected 'audio 0' or 'audio 1 ...'");
    if (present == 0) {
        if (!(input >> std::ws).eof())
            fail("unexpected trailing data in audio line");
        return std::nullopt;
    }
    AudioEmitterComponent value;
    int loop = 0, bus = 0, curve = 0;
    if (!(input >> std::quoted(value.audioResource) >> value.gain >> loop >>
          value.minimumDistance >> value.maximumDistance >> bus >> curve >> value.priority) ||
        !(input >> std::ws).eof() || (loop != 0 && loop != 1) || bus < 0 || bus > 1 || curve < 0 ||
        curve > 1)
        fail("malformed audio line");
    value.loop = loop == 1;
    value.bus = static_cast<AudioEmitterBus>(bus);
    value.attenuationCurve = static_cast<AudioAttenuationCurve>(curve);
    if (const char *field = audioEmitterError(value))
        fail(std::string("audio ") + field + " is out of range");
    return value;
}

std::string parsePhysicalMaterialLine(const std::string &line) {
    std::istringstream input(line);
    std::string keyword, path;
    if (!(input >> keyword >> std::quoted(path)) || keyword != "physical-material" ||
        !(input >> std::ws).eof())
        fail("malformed physical-material line: expected physical-material \"<path>\"");
    if (!validAssetReference(path, ".fpsphysmat"))
        fail("physical material must be empty or a project-relative .fpsphysmat reference");
    return path;
}

void requireWorldColor(core::Vec3 value, const char *field) {
    if (!finite(value) || value.x < 0 || value.x > 4 || value.y < 0 || value.y > 4 || value.z < 0 ||
        value.z > 4)
        fail(std::string("world lighting ") + field + " must be finite RGB in 0..4");
}

const std::vector<DocumentMigration> &sceneMigrations() {
    static const std::vector<DocumentMigration> migrations = [] {
        std::vector<DocumentMigration> steps;
        for (std::uint32_t version = 1; version < Scene::formatVersion; ++version)
            steps.push_back({version, [version](std::string_view body) {
                                 return migrateSceneBody(body, version);
                             }});
        return steps;
    }();
    return migrations;
}

Transform decompose(const core::Mat4 &matrix) {
    Transform result;
    result.position = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    core::Mat4 rotation = core::identity();
    std::array<float, 3> scales{};
    for (int column = 0; column < 3; ++column) {
        float length = 0;
        for (int row = 0; row < 3; ++row) {
            length += matrix.at(row, column) * matrix.at(row, column);
        }
        scales[column] = std::sqrt(length);
        if (!std::isfinite(scales[column]) || scales[column] <= 0) {
            fail("hierarchy world scale must be positive and finite");
        }
        for (int row = 0; row < 3; ++row) {
            rotation.at(row, column) = matrix.at(row, column) / scales[column];
        }
    }
    for (int a = 0; a < 3; ++a) {
        for (int b = a + 1; b < 3; ++b) {
            float dot = 0;
            for (int row = 0; row < 3; ++row) {
                dot += rotation.at(row, a) * rotation.at(row, b);
            }
            if (std::abs(dot) > .0001f) {
                fail("hierarchy produces shear; use uniform parent scale or aligned rotations");
            }
        }
    }
    result.scale = {scales[0], scales[1], scales[2]};
    const float horizontal = std::hypot(rotation.at(0, 0), rotation.at(1, 0));
    result.rotation.y = std::atan2(-rotation.at(2, 0), horizontal);
    if (horizontal > .000001f) {
        result.rotation.x = std::atan2(rotation.at(2, 1), rotation.at(2, 2));
        result.rotation.z = std::atan2(rotation.at(1, 0), rotation.at(0, 0));
    } else {
        result.rotation.x = 0;
        result.rotation.z = std::atan2(-rotation.at(0, 1), rotation.at(1, 1));
    }
    if (!finite(result.position)) {
        fail("hierarchy world position must be finite");
    }
    return result;
}

core::Mat4 inverse(const Transform &transform) {
    const auto rotation = core::modelMatrix({}, {1, 1, 1}, transform.rotation);
    auto inverseRotation = core::identity();
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            inverseRotation.at(row, column) = rotation.at(column, row);
        }
    }
    return core::multiply(core::modelMatrix({}, {1 / transform.scale.x, 1 / transform.scale.y,
                                                 1 / transform.scale.z}),
                          core::multiply(inverseRotation, core::modelMatrix({-transform.position.x,
                                                                             -transform.position.y,
                                                                             -transform.position.z},
                                                                            {1, 1, 1})));
}

} // namespace

std::uint64_t Scene::create(std::string name, const Transform &transform, bool mesh,
                            std::array<float, 4> tint, float tiling, std::uint32_t target,
                            Collider collider) {
    if (!validName(name) || !finite(transform.position) || !finite(transform.scale) ||
        !finite(transform.rotation) || transform.scale.x <= 0 || transform.scale.y <= 0 ||
        transform.scale.z <= 0) {
        fail("entity name/transform must be valid with positive scale");
    }
    if (!std::isfinite(tiling) || tiling <= 0 || tiling > 64) {
        fail("entity tiling must be in 0..64");
    }
    for (const auto channel : tint) {
        if (!std::isfinite(channel) || channel < 0 || channel > 1) {
            fail("entity tint channels must be in 0..1");
        }
    }
    if (static_cast<int>(collider.shape) > static_cast<int>(ColliderShape::Capsule) ||
        static_cast<int>(collider.motion) > static_cast<int>(ColliderMotion::Dynamic)) {
        fail("entity collider has an unknown shape or motion");
    }
    if (nextId == 0 || nextId == std::numeric_limits<std::uint64_t>::max())
        fail("scene-local entity id space is exhausted");
    // The legacy `target` shortcut, when set, drives the collider so both agree.
    if (target != 0) {
        collider.target = target;
    }
    const std::uint64_t id = nextId++;
    items.push_back(
        {id, std::move(name), transform, mesh, tint, tiling, collider.target, collider});
    return id;
}

bool Scene::destroy(std::uint64_t id) {
    const auto found =
        std::find_if(items.begin(), items.end(), [&](const Entity &e) { return e.id == id; });
    if (found == items.end()) {
        return false;
    }
    // Keep children alive at their world poses; no dangling parent references or surprise deletion.
    std::vector<std::pair<std::uint64_t, Transform>> children;
    for (const auto &entity : items) {
        if (entity.parent == id) {
            children.emplace_back(entity.id, worldTransform(entity.id));
        }
    }
    for (const auto &[child, transform] : children) {
        find(child)->transform = transform;
        find(child)->parent = 0;
    }
    items.erase(found);
    return true;
}

Entity *Scene::find(std::uint64_t id) {
    const auto found =
        std::find_if(items.begin(), items.end(), [&](const Entity &e) { return e.id == id; });
    return found == items.end() ? nullptr : &*found;
}

const Entity *Scene::find(std::uint64_t id) const {
    return const_cast<Scene *>(this)->find(id);
}

const std::vector<Entity> &Scene::entities() const {
    return items;
}

bool Scene::sameContent(const Scene &other) const {
    if (!(worldSettings == other.worldSettings))
        return false;
    if (items.size() != other.items.size())
        return false;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto &a = items[i];
        const auto &b = other.items[i];
        if (a.id != b.id || a.name != b.name || a.mesh != b.mesh || a.tiling != b.tiling ||
            a.target != b.target || a.parent != b.parent || a.meshAsset != b.meshAsset ||
            a.textureAsset != b.textureAsset || a.materialAsset != b.materialAsset ||
            a.gameObject != b.gameObject || a.solidInEditor != b.solidInEditor ||
            a.destructible != b.destructible || a.explosive != b.explosive || a.light != b.light ||
            a.audio != b.audio || a.postProcessVolume != b.postProcessVolume ||
            a.playerStart != b.playerStart || a.playerStartTeam != b.playerStartTeam ||
            a.collider.physicalMaterial != b.collider.physicalMaterial ||
            a.collider.shape != b.collider.shape || a.collider.motion != b.collider.motion ||
            a.collider.collisionEnabled != b.collider.collisionEnabled ||
            a.collider.queryEnabled != b.collider.queryEnabled ||
            a.collider.target != b.collider.target || a.collider.friction != b.collider.friction ||
            a.collider.restitution != b.collider.restitution ||
            a.collider.layer != b.collider.layer || a.collider.mask != b.collider.mask ||
            a.collider.massKg != b.collider.massKg ||
            a.collider.linearDamping != b.collider.linearDamping ||
            a.collider.angularDamping != b.collider.angularDamping ||
            a.collider.enableGravity != b.collider.enableGravity ||
            a.collider.dragCoefficient != b.collider.dragCoefficient ||
            a.collider.initialVelocity.x != b.collider.initialVelocity.x ||
            a.collider.initialVelocity.y != b.collider.initialVelocity.y ||
            a.collider.initialVelocity.z != b.collider.initialVelocity.z)
            return false;
        if (a.transform.position.x != b.transform.position.x ||
            a.transform.position.y != b.transform.position.y ||
            a.transform.position.z != b.transform.position.z ||
            a.transform.scale.x != b.transform.scale.x ||
            a.transform.scale.y != b.transform.scale.y ||
            a.transform.scale.z != b.transform.scale.z ||
            a.transform.rotation.x != b.transform.rotation.x ||
            a.transform.rotation.y != b.transform.rotation.y ||
            a.transform.rotation.z != b.transform.rotation.z || a.tint != b.tint)
            return false;
    }
    return true;
}

Transform Scene::worldTransform(std::uint64_t id) const {
    const auto *entity = find(id);
    if (!entity) {
        fail("hierarchy entity does not exist");
    }
    // A root entity's world transform is its own transform. Re-decomposing the matrix would
    // return an equivalent but different Euler triple (e.g. yaw -2.2 becomes x=pi, y=-0.9, z=pi),
    // and a caller that read it, changed one angle and wrote it back flipped the orientation.
    if (entity->parent == 0)
        return entity->transform;
    auto matrix = core::modelMatrix(entity->transform.position, entity->transform.scale,
                                    entity->transform.rotation);
    std::size_t depth = 0;
    while (entity->parent != 0) {
        entity = find(entity->parent);
        if (!entity) {
            fail("hierarchy parent does not exist");
        }
        if (++depth >= items.size()) {
            fail("hierarchy cycle detected");
        }
        matrix =
            core::multiply(core::modelMatrix(entity->transform.position, entity->transform.scale,
                                             entity->transform.rotation),
                           matrix);
    }
    return decompose(matrix);
}

std::vector<Entity> Scene::worldEntities() const {
    auto result = items;
    for (auto &entity : result) {
        entity.transform = worldTransform(entity.id);
        entity.parent = 0;
    }
    return result;
}

void Scene::setParent(std::uint64_t id, std::uint64_t parent, bool keepWorld) {
    auto *entity = find(id);
    if (!entity || (parent != 0 && !find(parent))) {
        fail("hierarchy entity or parent does not exist");
    }
    // Check before touching the document, including cycles through descendants.
    auto ancestor = parent;
    std::size_t depth = 0;
    while (ancestor != 0) {
        if (ancestor == id || ++depth > items.size()) {
            fail("hierarchy cycle detected");
        }
        const auto *node = find(ancestor);
        if (!node) {
            fail("hierarchy parent does not exist");
        }
        ancestor = node->parent;
    }
    auto local = entity->transform;
    if (keepWorld) {
        const auto world = worldTransform(id);
        local = parent == 0 ? world
                            : decompose(core::multiply(
                                  inverse(worldTransform(parent)),
                                  core::modelMatrix(world.position, world.scale, world.rotation)));
    }
    const auto before = *entity;
    entity->parent = parent;
    entity->transform = local;
    try {
        (void)worldEntities();
    } catch (...) {
        *entity = before;
        throw;
    }
}

void Scene::setLocalTransform(std::uint64_t id, const Transform &transform) {
    auto *entity = find(id);
    if (!entity) {
        fail("hierarchy entity does not exist");
    }
    const auto before = entity->transform;
    entity->transform = transform;
    try {
        (void)worldEntities();
    } catch (...) {
        entity->transform = before;
        throw;
    }
}

void Scene::setWorldTransform(std::uint64_t id, const Transform &transform) {
    const auto *entity = find(id);
    if (!entity) {
        fail("hierarchy entity does not exist");
    }
    const auto local =
        entity->parent == 0
            ? transform
            : decompose(core::multiply(
                  inverse(worldTransform(entity->parent)),
                  core::modelMatrix(transform.position, transform.scale, transform.rotation)));
    setLocalTransform(id, local);
}

void Scene::setGameObjectInstance(std::uint64_t id, std::string resourcePath,
                                  GameObjectOverrides overrides) {
    auto *entity = find(id);
    if (!entity)
        fail("game-object instance entity does not exist");
    validateAsset(resourcePath, ".fpsobj");
    if (resourcePath.empty() && overrides.weapon)
        fail("weapon component overrides require a game-object resource");
    if (resourcePath.empty() && !overrides.collider.empty())
        fail("collider overrides require a game-object resource");
    validateGameObjectOverrides(overrides);
    if (resourcePath.empty())
        entity->gameObject.reset();
    else
        entity->gameObject = GameObjectInstance{std::move(resourcePath), std::move(overrides)};
}

Scene Scene::defaultArena() {
    Scene scene;
    const auto add = [&](const ArenaBox &box) {
        scene.create(box.target != 0 ? "target" : "box",
                     {{box.position.x, box.position.y, box.position.z}, box.scale}, true, box.tint,
                     box.tiling, box.target,
                     {ColliderShape::Box, ColliderMotion::Static, true, true, box.target});
    };
    for (const auto &box : arenaBoxes) {
        add(box);
    }
    for (const auto &target : arenaTargets) {
        add(target);
    }
    return scene;
}

void validateWorldSettings(const WorldSettings &settings) {
    const auto &physics = settings.physics;
    if (!std::isfinite(physics.gravity) || physics.gravity < -100 || physics.gravity > 100)
        fail("world physics gravity is outside -100..100 m/s^2");
    if (!std::isfinite(physics.airDensity) || physics.airDensity < 0 || physics.airDensity > 2000)
        fail("world physics air density is outside 0..2000 kg/m^3");
    const auto &lighting = settings.lighting;
    if (!finite(lighting.sunDirection) ||
        std::sqrt(lighting.sunDirection.x * lighting.sunDirection.x +
                  lighting.sunDirection.y * lighting.sunDirection.y +
                  lighting.sunDirection.z * lighting.sunDirection.z) < 1e-6f)
        fail("world lighting sun direction must be finite and non-zero");
    requireWorldColor(lighting.sunColor, "sun color");
    if (!std::isfinite(lighting.sunIntensity) || lighting.sunIntensity < 0 ||
        lighting.sunIntensity > 16)
        fail("world lighting sun intensity is outside 0..16");
    requireWorldColor(lighting.skyAmbient, "sky ambient");
    requireWorldColor(lighting.groundAmbient, "ground ambient");
    requireWorldColor(lighting.horizonColor, "horizon color");
    requireWorldColor(lighting.zenithColor, "zenith color");
    if (!validAssetReference(settings.gameModeOverride, ".fpsgamemode"))
        fail("world game mode override must be empty or a project-relative .fpsgamemode");
}

void Scene::save(const std::filesystem::path &path) const {
    (void)worldEntities(); // Validate hierarchy before writing or replacing any file.
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << std::setprecision(std::numeric_limits<float>::max_digits10);
    text << "fps-scene " << formatVersion << '\n';
    validateWorldSettings(worldSettings);
    text << "world-physics " << worldSettings.physics.gravity << ' '
         << worldSettings.physics.airDensity << '\n';
    const auto &lighting = worldSettings.lighting;
    text << "world-light " << lighting.sunDirection.x << ' ' << lighting.sunDirection.y << ' '
         << lighting.sunDirection.z << ' ' << lighting.sunColor.x << ' ' << lighting.sunColor.y
         << ' ' << lighting.sunColor.z << ' ' << lighting.sunIntensity << ' '
         << (lighting.castShadows ? 1 : 0) << ' ' << lighting.skyAmbient.x << ' '
         << lighting.skyAmbient.y << ' ' << lighting.skyAmbient.z << ' ' << lighting.groundAmbient.x
         << ' ' << lighting.groundAmbient.y << ' ' << lighting.groundAmbient.z << ' '
         << lighting.horizonColor.x << ' ' << lighting.horizonColor.y << ' '
         << lighting.horizonColor.z << ' ' << lighting.zenithColor.x << ' '
         << lighting.zenithColor.y << ' ' << lighting.zenithColor.z << '\n';
    text << "world-game-mode " << std::quoted(worldSettings.gameModeOverride) << '\n';
    if (legacyAntiAliasingValue)
        text << "legacy-aa-migration " << (*legacyAntiAliasingValue ? 1 : 0) << '\n';
    std::vector<const Entity *> orderedEntities;
    orderedEntities.reserve(items.size());
    for (const auto &entity : items)
        orderedEntities.push_back(&entity);
    std::sort(orderedEntities.begin(), orderedEntities.end(),
              [](const Entity *left, const Entity *right) { return left->id < right->id; });
    for (const auto *entityPointer : orderedEntities) {
        const auto &entity = *entityPointer;
        validateMeshAsset(entity.meshAsset);
        validateTextureAsset(entity.textureAsset);
        validateAsset(entity.materialAsset, ".fpsmat");
        validateAsset(entity.gameObject ? entity.gameObject->blueprintResource : "", ".fpsobj");
        if (entity.gameObject)
            validateGameObjectOverrides(entity.gameObject->overrides);
        text << "entity " << entity.id << ' ' << entity.name << '\n';
        text << "transform " << entity.transform.position.x << ' ' << entity.transform.position.y
             << ' ' << entity.transform.position.z << ' ' << entity.transform.scale.x << ' '
             << entity.transform.scale.y << ' ' << entity.transform.scale.z << ' '
             << entity.transform.rotation.x << ' ' << entity.transform.rotation.y << ' '
             << entity.transform.rotation.z << '\n';
        text << "mesh " << (entity.mesh ? 1 : 0) << ' ' << entity.tint[0] << ' ' << entity.tint[1]
             << ' ' << entity.tint[2] << ' ' << entity.tint[3] << ' ' << entity.tiling << ' '
             << entity.target << '\n';
        text << "collider " << static_cast<int>(entity.collider.shape) << ' '
             << static_cast<int>(entity.collider.motion) << ' '
             << (entity.collider.collisionEnabled ? 1 : 0) << ' '
             << (entity.collider.queryEnabled ? 1 : 0) << ' ' << entity.collider.target << ' '
             << entity.collider.friction << ' ' << entity.collider.restitution << ' '
             << entity.collider.layer << ' ' << entity.collider.mask << ' '
             << entity.collider.massKg << ' ' << entity.collider.linearDamping << ' '
             << entity.collider.angularDamping << ' ' << (entity.collider.enableGravity ? 1 : 0)
             << ' ' << entity.collider.dragCoefficient << ' ' << entity.collider.initialVelocity.x
             << ' ' << entity.collider.initialVelocity.y << ' ' << entity.collider.initialVelocity.z
             << '\n';
        text << "parent " << entity.parent << '\n';
        text << "asset " << std::quoted(entity.meshAsset) << '\n';
        text << "texture " << std::quoted(entity.textureAsset) << '\n';
        text << "material " << std::quoted(entity.materialAsset) << '\n';
        text << "gameobject "
             << std::quoted(entity.gameObject ? entity.gameObject->blueprintResource : "") << '\n';
        const auto &overrides =
            entity.gameObject ? entity.gameObject->overrides : GameObjectOverrides{};
        text << "weapon-overrides " << static_cast<bool>(overrides.weapon);
        if (overrides.weapon) {
            const auto writeOptional = [&](const auto &value) {
                text << ' ' << static_cast<bool>(value) << ' ' << value.value_or(0);
            };
            writeOptional(overrides.weapon->damage);
            writeOptional(overrides.weapon->fireInterval);
            writeOptional(overrides.weapon->magazine);
            writeOptional(overrides.weapon->reserve);
            writeOptional(overrides.weapon->reloadSeconds);
            writeOptional(overrides.weapon->range);
        }
        text << '\n';
        text << "editor " << (entity.solidInEditor ? 1 : 0) << '\n';
        text << "destructible " << (entity.destructible ? 1 : 0);
        if (const auto &d = entity.destructible) {
            if (const char *field = destructibleError(*d))
                fail(std::string("entity destructible ") + field + " is out of range");
            text << ' ' << (d->enabled ? 1 : 0) << ' ' << std::quoted(d->preset) << ' '
                 << d->healthScale << ' ' << static_cast<int>(d->anchor) << ' ' << d->cellSize;
        }
        text << '\n';
        text << "explosive " << (entity.explosive ? 1 : 0);
        if (const auto &e = entity.explosive) {
            if (const char *field = explosiveError(*e))
                fail(std::string("entity explosive ") + field + " is out of range");
            text << ' ' << (e->enabled ? 1 : 0) << ' ' << e->radius << ' ' << e->damage << ' '
                 << e->falloff << ' ' << e->impulse << ' ' << e->delay << ' '
                 << std::quoted(e->effect) << ' ' << std::quoted(e->sound) << ' ' << e->shake;
        }
        text << '\n';
        if (!validAssetReference(entity.collider.physicalMaterial, ".fpsphysmat"))
            fail("entity physical material must be a project-relative .fpsphysmat reference");
        text << "physical-material " << std::quoted(entity.collider.physicalMaterial) << '\n';
        // ADR 0049: per-field collider overrides of a Blueprint instance.
        auto colliderOverrides = entity.gameObject ? entity.gameObject->overrides.collider
                                                   : ColliderComponentOverrides{};
        colliderOverrides.normalize();
        text << "collider-overrides " << colliderOverrides.fields;
        if (!colliderOverrides.empty()) {
            const auto &c = colliderOverrides.values;
            text << ' ' << static_cast<int>(c.shape) << ' ' << static_cast<int>(c.motion) << ' '
                 << (c.collisionEnabled ? 1 : 0) << ' ' << (c.queryEnabled ? 1 : 0) << ' '
                 << c.layer << ' ' << c.mask << ' ' << c.friction << ' ' << c.restitution << ' '
                 << std::quoted(c.physicalMaterial) << ' ' << c.massKg << ' ' << c.linearDamping
                 << ' ' << c.angularDamping << ' ' << (c.enableGravity ? 1 : 0) << ' '
                 << c.dragCoefficient << ' ' << c.initialVelocityX << ' ' << c.initialVelocityY
                 << ' ' << c.initialVelocityZ;
        }
        text << '\n';
        text << "light " << (entity.light ? 1 : 0);
        if (const auto &l = entity.light) {
            if (const char *field = lightError(*l))
                fail(std::string("entity light ") + field + " is out of range");
            text << ' ' << static_cast<int>(l->type) << ' ' << (l->enabled ? 1 : 0) << ' '
                 << l->color[0] << ' ' << l->color[1] << ' ' << l->color[2] << ' ' << l->intensity
                 << ' ' << l->radius << ' ' << l->sourceRadius << ' ' << l->innerConeDegrees << ' '
                 << l->outerConeDegrees << ' ' << (l->castShadows ? 1 : 0) << ' ' << l->shadowBias
                 << ' ' << l->shadowSlopeBias << ' ' << (l->atmosphereSun ? 1 : 0) << ' '
                 << static_cast<int>(l->skySource) << ' ' << l->lowerColor[0] << ' '
                 << l->lowerColor[1] << ' ' << l->lowerColor[2] << ' ' << l->dynamicShadowDistance
                 << ' ' << l->numCascades << ' ' << l->cascadeDistributionExponent << ' '
                 << l->cascadeTransitionFraction;
        }
        text << '\n';
        text << "audio " << (entity.audio ? 1 : 0);
        if (const auto &a = entity.audio) {
            if (const char *field = audioEmitterError(*a))
                fail(std::string("entity audio ") + field + " is out of range");
            text << ' ' << std::quoted(a->audioResource) << ' ' << a->gain << ' '
                 << (a->loop ? 1 : 0) << ' ' << a->minimumDistance << ' ' << a->maximumDistance
                 << ' ' << static_cast<int>(a->bus) << ' ' << static_cast<int>(a->attenuationCurve)
                 << ' ' << a->priority;
        }
        text << '\n';
        text << "player-start " << (entity.playerStart ? 1 : 0) << ' ' << entity.playerStartTeam
             << '\n';
        text << "post-process-volume " << static_cast<bool>(entity.postProcessVolume);
        if (const auto &volume = entity.postProcessVolume) {
            if (const char *field = postProcessVolumeError(*volume))
                fail(std::string("entity post-process volume ") + field + " is out of range");
            text << ' ' << static_cast<unsigned>(volume->mode) << ' ' << (volume->enabled ? 1 : 0)
                 << ' ' << volume->priority << ' ' << volume->blendRadius << ' '
                 << volume->blendWeight << ' ' << volume->overrides << ' ' << volume->exposure
                 << ' ' << volume->tonemapper << ' ' << volume->contrast << ' '
                 << volume->saturation << ' ' << volume->vignette;
        }
        text << '\n';
        text << "end\n";
    }
    static std::atomic<std::uint64_t> nextSaveId{0};
    const auto saveId = std::chrono::steady_clock::now().time_since_epoch().count() ^
                        nextSaveId.fetch_add(1, std::memory_order_relaxed);
    const auto suffix = ".tmp-" + std::to_string(saveId);
    auto temporary = path;
    temporary += suffix;
    auto backup = path;
    backup += ".bak-" + std::to_string(saveId);
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file || !(file << text.str())) {
            fail("could not write scene file");
        }
    }
    std::error_code error;
    const bool existed = std::filesystem::exists(path);
    if (existed) {
        std::filesystem::rename(path, backup, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            fail("could not preserve the existing scene file");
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
        fail("could not atomically replace scene file");
    }
    if (existed)
        std::filesystem::remove(backup, error);
}

Scene Scene::load(const std::filesystem::path &path) {
    std::ifstream source(path, std::ios::binary);
    if (!source) {
        fail("scene file could not be opened");
    }
    const std::string raw{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
    if (source.bad())
        fail("scene file read failed");
    const auto migrated =
        migrateVersionedDocument(raw, "fps-scene", formatVersion, sceneMigrations());
    std::istringstream file(migrated);
    std::string line;
    if (!std::getline(file, line)) {
        fail("scene file is empty");
    }
    std::istringstream header(line);
    std::string magic;
    std::uint32_t version = 0;
    if (!(header >> magic >> version) || magic != "fps-scene") {
        fail("expected an fps-scene header");
    }
    if (version != formatVersion)
        fail("version migration did not produce the current scene format");
    Scene scene;
    std::optional<PostProcessVolumeComponent> migratedPostProcess;
    std::optional<bool> migratedFxaa;
    std::uint64_t lastId = 0;
    while (std::getline(file, line)) {
        std::istringstream entityLine(line);
        std::string keyword;
        if (!(entityLine >> keyword)) {
            continue;
        }
        if (keyword == "migrated-post-process") {
            if (migratedPostProcess || migratedFxaa)
                fail("duplicate migrated-post-process record");
            PostProcessVolumeComponent value;
            int fxaa = 0;
            if (!(entityLine >> value.exposure >> value.tonemapper >> value.contrast >>
                  value.saturation >> value.vignette >> fxaa) ||
                (fxaa != 0 && fxaa != 1) || !(entityLine >> std::ws).eof())
                fail("malformed migrated-post-process record");
            value.mode = PostProcessVolumeMode::Unbound;
            value.enabled = true;
            value.priority = 0;
            value.blendRadius = 0;
            value.blendWeight = 1;
            value.overrides = postProcessVolumeImplementedFields;
            if (const char *field = postProcessVolumeError(value))
                fail(std::string("migrated post-process ") + field + " is out of range");
            migratedPostProcess = value;
            migratedFxaa = fxaa != 0;
            continue;
        }
        if (keyword == "legacy-aa-migration") {
            int method = -1;
            if (scene.legacyAntiAliasingValue || !(entityLine >> method) ||
                (method != 0 && method != 1) || !(entityLine >> std::ws).eof())
                fail("malformed or duplicate legacy-aa-migration record");
            scene.legacyAntiAliasingValue = method == 1;
            continue;
        }
        if (keyword == "world-physics") {
            auto &physics = scene.worldSettings.physics;
            if (!(entityLine >> physics.gravity >> physics.airDensity) ||
                !(entityLine >> std::ws).eof())
                fail("malformed world-physics line");
            validateWorldSettings(scene.worldSettings);
            continue;
        }
        if (keyword == "world-light") {
            auto &lighting = scene.worldSettings.lighting;
            int shadows = 0;
            if (!(entityLine >> lighting.sunDirection.x >> lighting.sunDirection.y >>
                  lighting.sunDirection.z >> lighting.sunColor.x >> lighting.sunColor.y >>
                  lighting.sunColor.z >> lighting.sunIntensity >> shadows >>
                  lighting.skyAmbient.x >> lighting.skyAmbient.y >> lighting.skyAmbient.z >>
                  lighting.groundAmbient.x >> lighting.groundAmbient.y >>
                  lighting.groundAmbient.z >> lighting.horizonColor.x >> lighting.horizonColor.y >>
                  lighting.horizonColor.z >> lighting.zenithColor.x >> lighting.zenithColor.y >>
                  lighting.zenithColor.z) ||
                (shadows != 0 && shadows != 1) || !(entityLine >> std::ws).eof())
                fail("malformed world-light line");
            lighting.castShadows = shadows != 0;
            validateWorldSettings(scene.worldSettings);
            continue;
        }
        if (keyword == "world-game-mode") {
            if (!(entityLine >> std::quoted(scene.worldSettings.gameModeOverride)) ||
                !(entityLine >> std::ws).eof())
                fail("malformed world-game-mode line");
            validateWorldSettings(scene.worldSettings);
            continue;
        }
        if (keyword != "entity") {
            fail("unexpected keyword " + keyword);
        }
        std::uint64_t id = 0;
        std::string name;
        if (!(entityLine >> id >> name)) {
            fail("malformed entity header");
        }
        if (id == 0 || id == std::numeric_limits<std::uint64_t>::max() || id <= lastId) {
            fail("entity ids must be unique and increasing");
        }
        std::string transformLine;
        std::string meshLine;
        std::string colliderLine;
        std::string parentLine;
        std::string assetLine;
        std::string textureLine;
        std::string gameObjectLine;
        std::string overridesLine;
        std::string endLine;
        if (!std::getline(file, transformLine) || !std::getline(file, meshLine)) {
            fail("entity block is truncated");
        }
        if (!std::getline(file, colliderLine))
            fail("entity collider block is truncated");
        if (!std::getline(file, parentLine)) {
            fail("entity parent block is truncated");
        }
        if (!std::getline(file, assetLine))
            fail("entity asset block is truncated");
        if (!std::getline(file, textureLine))
            fail("entity texture block is truncated");
        std::string renderMaterialLine;
        if (!std::getline(file, renderMaterialLine))
            fail("entity material block is truncated");
        if (!std::getline(file, gameObjectLine) || !std::getline(file, overridesLine))
            fail("entity game-object instance block is truncated");
        std::string editorLine;
        if (!std::getline(file, editorLine))
            fail("entity editor block is truncated");
        std::string destructibleLine;
        if (!std::getline(file, destructibleLine))
            fail("entity destructible block is truncated");
        std::string explosiveLine, materialLine;
        if (!std::getline(file, explosiveLine) || !std::getline(file, materialLine))
            fail("entity explosive/physical-material block is truncated");
        std::string colliderOverridesLine;
        if (!std::getline(file, colliderOverridesLine))
            fail("entity collider-overrides block is truncated");
        std::string lightLine, audioLine, playerStartLine, postProcessVolumeLine;
        if (!std::getline(file, lightLine) || !std::getline(file, audioLine) ||
            !std::getline(file, playerStartLine) || !std::getline(file, postProcessVolumeLine))
            fail("entity light/audio block is truncated");
        if (!std::getline(file, endLine)) {
            fail("entity block is truncated");
        }
        Transform transform;
        std::istringstream transformStream(transformLine);
        std::string transformKeyword;
        transformStream >> transformKeyword >> transform.position.x >> transform.position.y >>
            transform.position.z >> transform.scale.x >> transform.scale.y >> transform.scale.z;
        transformStream >> transform.rotation.x >> transform.rotation.y >> transform.rotation.z;
        if (transformKeyword != "transform" || !transformStream) {
            fail("malformed transform line");
        }
        int mesh = 0;
        std::array<float, 4> tint{};
        float tiling = 0;
        std::uint32_t target = 0;
        std::istringstream meshStream(meshLine);
        std::string meshKeyword;
        meshStream >> meshKeyword >> mesh >> tint[0] >> tint[1] >> tint[2] >> tint[3] >> tiling >>
            target;
        if (meshKeyword != "mesh" || !meshStream || (mesh != 0 && mesh != 1) ||
            endLine.find("end") != 0) {
            fail("malformed mesh line");
        }
        Collider collider;
        int shape = 0;
        int motion = 0;
        int collisionEnabled = 0;
        int queryEnabled = 0;
        std::uint32_t colliderTarget = 0;
        float friction = 0;
        float restitution = 0;
        std::uint32_t layer = 0;
        std::uint32_t mask = 0;
        float massKg = 0;
        float linearDamping = 0;
        float angularDamping = 0;
        int gravity = 0;
        float dragCoefficient = 0;
        core::Vec3 initialVelocity{};
        std::istringstream colliderStream(colliderLine);
        std::string colliderKeyword;
        colliderStream >> colliderKeyword >> shape >> motion >> collisionEnabled >> queryEnabled >>
            colliderTarget >> friction >> restitution >> layer >> mask >> massKg >> linearDamping >>
            angularDamping >> gravity >> dragCoefficient >> initialVelocity.x >>
            initialVelocity.y >> initialVelocity.z;
        if (!colliderStream || !std::isfinite(friction) || friction < 0 || friction > 4 ||
            !std::isfinite(restitution) || restitution < 0 || restitution > 1 || layer == 0 ||
            (layer & (layer - 1)) != 0)
            fail("malformed collider line: friction must be 0..4, restitution 0..1 and the "
                 "collision layer a single channel bit");
        if (!std::isfinite(massKg) || (massKg != 0 && (massKg < 0.01f || massKg > 100000)) ||
            !std::isfinite(linearDamping) || linearDamping < 0 || linearDamping > 10 ||
            !std::isfinite(angularDamping) || angularDamping < 0 || angularDamping > 10 ||
            (gravity != 0 && gravity != 1))
            fail("malformed collider line: mass must be 0 (automatic) or 0.01..100000 kg, "
                 "damping 0..10 and gravity 0 or 1");
        if (!std::isfinite(dragCoefficient) || dragCoefficient < 0 || dragCoefficient > 5 ||
            !finite(initialVelocity) || std::abs(initialVelocity.x) > 1000 ||
            std::abs(initialVelocity.y) > 1000 || std::abs(initialVelocity.z) > 1000)
            fail("malformed collider line: drag coefficient must be 0..5 and each initial "
                 "velocity axis -1000..1000 m/s");
        if (colliderKeyword != "collider" || !colliderStream ||
            shape < static_cast<int>(ColliderShape::None) ||
            shape > static_cast<int>(ColliderShape::Capsule) ||
            motion < static_cast<int>(ColliderMotion::Static) ||
            motion > static_cast<int>(ColliderMotion::Dynamic) ||
            (collisionEnabled != 0 && collisionEnabled != 1) ||
            (queryEnabled != 0 && queryEnabled != 1)) {
            fail("malformed collider line");
        }
        collider.shape = static_cast<ColliderShape>(shape);
        collider.motion = static_cast<ColliderMotion>(motion);
        collider.collisionEnabled = collisionEnabled == 1;
        collider.queryEnabled = queryEnabled == 1;
        collider.target = colliderTarget;
        collider.friction = friction;
        collider.restitution = restitution;
        collider.physicalMaterial = parsePhysicalMaterialLine(materialLine);
        collider.layer = layer;
        collider.mask = mask;
        collider.massKg = massKg;
        collider.linearDamping = linearDamping;
        collider.angularDamping = angularDamping;
        collider.enableGravity = gravity == 1;
        collider.dragCoefficient = dragCoefficient;
        collider.initialVelocity = initialVelocity;
        scene.nextId = id;
        const auto created =
            scene.create(name, transform, mesh == 1, tint, tiling, target, collider);
        if (created != id) {
            fail("internal id mismatch");
        }
        std::istringstream parentStream(parentLine);
        std::string parentKeyword;
        std::uint64_t parent = 0;
        if (!(parentStream >> parentKeyword >> parent) || parentKeyword != "parent" ||
            !(parentStream >> std::ws).eof()) {
            fail("malformed parent line");
        }
        scene.find(created)->parent = parent;
        std::istringstream assetStream(assetLine);
        std::string assetKeyword, asset;
        if (!(assetStream >> assetKeyword >> std::quoted(asset)) || assetKeyword != "asset" ||
            !(assetStream >> std::ws).eof())
            fail("malformed asset line");
        validateMeshAsset(asset);
        scene.find(created)->meshAsset = asset;
        std::istringstream textureStream(textureLine);
        std::string textureKeyword, texture;
        if (!(textureStream >> textureKeyword >> std::quoted(texture)) ||
            textureKeyword != "texture" || !(textureStream >> std::ws).eof())
            fail("malformed texture line");
        validateTextureAsset(texture);
        scene.find(created)->textureAsset = texture;
        std::istringstream renderMaterialStream(renderMaterialLine);
        std::string renderMaterialKeyword, renderMaterial;
        if (!(renderMaterialStream >> renderMaterialKeyword >> std::quoted(renderMaterial)) ||
            renderMaterialKeyword != "material" || !(renderMaterialStream >> std::ws).eof())
            fail("malformed material line");
        validateAsset(renderMaterial, ".fpsmat");
        scene.find(created)->materialAsset = renderMaterial;
        std::istringstream gameObjectStream(gameObjectLine);
        std::string gameObjectKeyword, gameObject;
        if (!(gameObjectStream >> gameObjectKeyword >> std::quoted(gameObject)) ||
            gameObjectKeyword != "gameobject" || !(gameObjectStream >> std::ws).eof())
            fail("malformed game-object reference line");
        validateAsset(gameObject, ".fpsobj");
        auto *instance = scene.find(created);
        if (!gameObject.empty())
            instance->gameObject = GameObjectInstance{std::move(gameObject), {}};
        std::istringstream overrideStream(overridesLine);
        std::string overrideKeyword;
        int hasWeapon = 0;
        if (!(overrideStream >> overrideKeyword >> hasWeapon) ||
            overrideKeyword != "weapon-overrides" || (hasWeapon != 0 && hasWeapon != 1))
            fail("malformed weapon override header");
        if (hasWeapon) {
            WeaponComponentOverrides values;
            const auto readOptional = [&](auto &field) {
                int present = 0;
                typename std::decay_t<decltype(field)>::value_type value{};
                if (!(overrideStream >> present >> value) || (present != 0 && present != 1))
                    fail("malformed typed weapon override");
                if (present)
                    field = value;
            };
            readOptional(values.damage);
            readOptional(values.fireInterval);
            readOptional(values.magazine);
            readOptional(values.reserve);
            readOptional(values.reloadSeconds);
            readOptional(values.range);
            if (!instance->gameObject)
                instance->gameObject = GameObjectInstance{};
            instance->gameObject->overrides.weapon = std::move(values);
        }
        if (!(overrideStream >> std::ws).eof())
            fail("unexpected trailing data in weapon overrides");
        if (instance->gameObject && instance->gameObject->blueprintResource.empty()) {
            if (instance->gameObject->overrides.weapon)
                fail("weapon overrides require a game-object resource");
            instance->gameObject.reset();
        }
        if (instance->gameObject)
            validateGameObjectOverrides(instance->gameObject->overrides);
        std::istringstream editorStream(editorLine);
        std::string editorKeyword;
        int solid = 0;
        if (!(editorStream >> editorKeyword >> solid) || editorKeyword != "editor" ||
            (solid != 0 && solid != 1) || !(editorStream >> std::ws).eof())
            fail("malformed editor line: expected 'editor 0' or 'editor 1'");
        instance->solidInEditor = solid == 1;
        instance->destructible = parseDestructible(destructibleLine);
        instance->explosive = parseExplosive(explosiveLine);
        const auto colliderOverrides = parseColliderOverrides(colliderOverridesLine);
        if (!colliderOverrides.empty()) {
            if (!instance->gameObject)
                fail("collider overrides require a game-object resource");
            instance->gameObject->overrides.collider = colliderOverrides;
        }
        instance->light = parseLight(lightLine);
        instance->audio = parseAudio(audioLine);
        std::istringstream playerStartStream(playerStartLine);
        std::string playerStartKeyword;
        int playerStart = 0;
        int playerStartTeam = -1;
        if (!(playerStartStream >> playerStartKeyword >> playerStart >> playerStartTeam) ||
            playerStartKeyword != "player-start" || (playerStart != 0 && playerStart != 1) ||
            playerStartTeam < -1 || playerStartTeam > 7 || !(playerStartStream >> std::ws).eof())
            fail("malformed player-start line: expected 'player-start <0|1> <-1..7>'");
        instance->playerStart = playerStart == 1;
        instance->playerStartTeam = playerStartTeam;
        instance->postProcessVolume = parsePostProcessVolume(postProcessVolumeLine);
        lastId = id;
        scene.nextId = id + 1;
    }
    if (file.bad()) {
        fail("scene file read failed");
    }
    if (migratedPostProcess) {
        if (scene.legacyAntiAliasingValue)
            fail("legacy anti-aliasing migration appears both in the document and its migration");
        const auto id = scene.create("PostProcessVolume_Legacy", {}, false, {1, 1, 1, 1}, 1, 0,
                                     disabledCollider());
        scene.find(id)->postProcessVolume = *migratedPostProcess;
        scene.legacyAntiAliasingValue = migratedFxaa;
    }
    (void)scene.worldEntities(); // Forward references resolve only after every entity is loaded.
    return scene;
}

} // namespace fps::scene
