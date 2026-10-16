#include "engine/gameplay/gameplay-content.hpp"
#include "engine/resources/asset-registry.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "gameplay/fps/player.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

// ADR 0048 data formats: Physical Material, Effect, Sound Cue, Destruction Preset and Project
// Settings documents parse, round-trip, validate and reject bad data; the runtime content
// library resolves references, assigns surfaces only from materials and drives penetration.

namespace {

using namespace fps;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *fragment) {
    try {
        function();
    } catch (const std::exception &error) {
        if (std::string(error.what()).find(fragment) != std::string::npos)
            return;
        throw std::runtime_error(std::string("wrong rejection diagnostic for '") + fragment +
                                 "': " + error.what());
    }
    throw std::runtime_error(std::string("invalid data was accepted: ") + fragment);
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-content-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        std::filesystem::create_directories(path);
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void physicalMaterialFormat() {
    scene::PhysicalMaterialAsset concrete;
    concrete.name = "Concrete";
    concrete.surface = scene::SurfaceType::Concrete;
    concrete.friction = .7f;
    concrete.density = 2400;
    concrete.impactEffect = "fx/impact-concrete.fpsfx";
    concrete.impactSound = "audio/cues/impact-concrete.fpscue";
    concrete.damageMultiplier = {.05f, .4f, 3, .2f, 1};
    const auto text = scene::serializePhysicalMaterial(concrete);
    require(text.rfind("fps-physical-material 1\n", 0) == 0 &&
                text.find("surface concrete\n") != std::string::npos &&
                text.find("damage-explosive 3\n") != std::string::npos,
            "physical materials serialize with named enums and per-damage-type multipliers");
    require(scene::parsePhysicalMaterial(text) == concrete, "physical materials round-trip");
    require(concrete.multiplier(scene::DamageType::Explosive) == 3, "multiplier lookup");
    // Hand-written documents: any field order, comments, defaults for omitted fields.
    const auto minimal = scene::parsePhysicalMaterial(
        "fps-physical-material 1\n# comment\ndensity 450\nname \"Wood\"\nsurface 2\n");
    require(minimal.name == "Wood" && minimal.surface == scene::SurfaceType::Wood &&
                minimal.density == 450 && minimal.friction == .6f,
            "fields are keyed by name; numeric enums and defaults are accepted");
    rejects([] { (void)scene::parsePhysicalMaterial("fps-physical-material 1\nfriction 9\n"); },
            "friction");
    rejects([] { (void)scene::parsePhysicalMaterial("fps-physical-material 1\nbogus 1\n"); },
            "unknown field 'bogus'");
    rejects(
        [] {
            (void)scene::parsePhysicalMaterial("fps-physical-material 1\ndensity 1\ndensity 2\n");
        },
        "duplicate field");
    rejects(
        [] {
            (void)scene::parsePhysicalMaterial(
                "fps-physical-material 1\nimpact-effect \"../x.fpsfx\"\n");
        },
        "impact-effect");
    rejects([] { (void)scene::parsePhysicalMaterial("fps-physical-material 2\n"); },
            "unsupported version 2");
    rejects([] { (void)scene::parsePhysicalMaterial("fps-effect 1\n"); },
            "expected fps-physical-material header");
    auto bad = concrete;
    bad.damageMultiplier[0] = -1;
    rejects([&] { (void)scene::serializePhysicalMaterial(bad); }, "damage-bullet");
}

void effectFormat() {
    scene::EffectAsset effect;
    effect.name = "Sparks";
    effect.sound = "audio/cues/impact-metal.fpscue";
    effect.scaleJitter = {.8f, 1.2f};
    scene::EmitterAsset sparks;
    sparks.count = {9, 9};
    sparks.colorStart = {1, .66f, .25f, 1};
    sparks.emissiveStart = 5;
    sparks.direction = scene::EmitterDirection::Reflect;
    scene::EmitterAsset decal;
    decal.type = scene::EmitterType::Decal;
    decal.mesh = "builtin:cylinder";
    effect.emitters = {sparks, decal};
    const auto text = scene::serializeEffect(effect);
    require(text.find("emitter\n  type burst\n") != std::string::npos &&
                text.find("  direction reflect\n") != std::string::npos &&
                text.find("endemitter\n") != std::string::npos,
            "effects serialize emitter blocks");
    require(scene::parseEffect(text) == effect, "effects round-trip with every emitter");
    const auto refs = scene::references(effect);
    require(std::any_of(refs.begin(), refs.end(),
                        [](const auto &ref) { return ref.second == ".fpscue"; }) &&
                std::none_of(refs.begin(), refs.end(),
                             [](const auto &ref) { return ref.first.rfind("builtin:", 0) == 0; }),
            "references list asset paths but never built-in meshes");
    rejects([] { (void)scene::parseEffect("fps-effect 1\nname \"A\"\nemitter\ntype burst\n"); },
            "missing endemitter");
    rejects([] { (void)scene::parseEffect("fps-effect 1\nname \"A\"\nendemitter\n"); },
            "endemitter without emitter");
    rejects(
        [] {
            (void)scene::parseEffect("fps-effect 1\nname \"A\"\nemitter\ncount 5 2\nendemitter\n");
        },
        "count");
    rejects(
        [] {
            (void)scene::parseEffect(
                "fps-effect 1\nname \"A\"\nemitter\ndirection sideways\nendemitter\n");
        },
        "unknown 'direction' value");
    const auto single =
        scene::parseEffect("fps-effect 1\nname \"A\"\nemitter\nlifetime 0.5\nendemitter\n");
    require(single.emitters.front().lifetime == scene::FloatRange{.5f, .5f},
            "a single range value is a constant range");
}

void soundCueFormat() {
    scene::SoundCueAsset cue;
    cue.name = "Shot";
    cue.clips = {"a/one.wav", "a/two.wav"};
    cue.volume = {.85f, 1};
    cue.spatial = false;
    cue.priority = 20;
    const auto text = scene::serializeSoundCue(cue);
    require(text.find("clip \"a/one.wav\"\nclip \"a/two.wav\"\n") != std::string::npos,
            "clips are repeated records");
    require(scene::parseSoundCue(text) == cue, "sound cues round-trip");
    rejects([] { (void)scene::parseSoundCue("fps-sound-cue 1\nname \"Empty\"\n"); },
            "at least one .wav clip");
    rejects(
        [] {
            (void)scene::parseSoundCue(
                "fps-sound-cue 1\nname \"A\"\nclip \"a.wav\"\nmin-distance 9\nmax-distance 2\n");
        },
        "max-distance");
    rejects([] { (void)scene::parseSoundCue("fps-sound-cue 1\nname \"A\"\nclip \"a.mp3\"\n"); },
            "clip");
}

void destructionPresetAndSettingsFormat() {
    scene::DestructionPresetAsset preset;
    preset.name = "Wall";
    preset.mode = scene::DestructionMode::Cells;
    preset.supportDistance = 3;
    preset.persistence = scene::DebrisPersistence::Persist;
    preset.dustEffect = "fx/dust.fpsfx";
    const auto text = scene::serializeDestructionPreset(preset);
    require(text.find("mode cells\n") != std::string::npos &&
                text.find("persistence persist\n") != std::string::npos,
            "presets serialize their mode and persistence by name");
    require(scene::parseDestructionPreset(text) == preset, "presets round-trip");
    rejects(
        [] {
            (void)scene::parseDestructionPreset(
                "fps-destruction-preset 1\nname \"A\"\nfragments 1\n");
        },
        "fragments");
    rejects(
        [] {
            (void)scene::parseDestructionPreset(
                "fps-destruction-preset 1\nname \"A\"\nmode shatter\n");
        },
        "unknown 'mode' value");
    scene::ProjectSettingsAsset settings;
    settings.defaultPhysicalMaterial = "physics/materials/concrete.fpsphysmat";
    settings.maxParticles = 500;
    settings.debrisBudget = 64;
    require(scene::parseProjectSettings(scene::serializeProjectSettings(settings)) == settings,
            "project settings round-trip");
    const auto legacySettings = scene::parseProjectSettings("fps-project-settings 2\n");
    require(scene::effectiveProjectAntiAliasingMethod(legacySettings, false) ==
                    scene::ProjectAntiAliasingMethod::None &&
                scene::effectiveProjectAntiAliasingMethod(legacySettings, true) ==
                    scene::ProjectAntiAliasingMethod::Fxaa,
            "loading project settings with a legacy scene must migrate that scene's AA flag");
    require(scene::serializeProjectSettings(settings).starts_with("fps-project-settings 6\n") &&
                scene::parseProjectSettings("fps-project-settings 2\ndefault-game-mode \"\"\n")
                        .antiAliasingMethod == scene::ProjectAntiAliasingMethod::Fxaa &&
                scene::parseProjectSettings("fps-project-settings 2\n").antiAliasingMethodMigrated,
            "project settings v1/v2 must migrate with the FXAA method and v6 serialization");
    // ADR 0064 default loadout (v4): repeated loadout-item records round-trip in order, and a
    // v3 document migrates with an empty loadout.
    auto loadoutSettings = settings;
    loadoutSettings.defaultLoadout = {"items/rifle-a.fpsitem", "items/rifle-b.fpsitem"};
    const auto loadoutText = scene::serializeProjectSettings(loadoutSettings);
    require(scene::parseProjectSettings(loadoutText).defaultLoadout ==
                    loadoutSettings.defaultLoadout &&
                scene::parseProjectSettings("fps-project-settings 3\n").defaultLoadout.empty(),
            "the default loadout must round-trip in order and migrate empty from v3");
    auto noAa = settings;
    noAa.antiAliasingMethod = scene::ProjectAntiAliasingMethod::None;
    require(scene::parseProjectSettings(scene::serializeProjectSettings(noAa)) == noAa,
            "project rendering AA method must round-trip independently of per-user quality");
    require(scene::effectiveProjectAntiAliasingMethod(noAa, true) ==
                scene::ProjectAntiAliasingMethod::None,
            "an explicit v3 project AA choice takes precedence over legacy scene metadata");
    rejects(
        [] {
            (void)scene::parseProjectSettings("fps-project-settings 3\nanti-aliasing-method taa\n");
        },
        "unknown 'anti-aliasing-method' value");
    rejects(
        [] { (void)scene::parseProjectSettings("fps-project-settings 1\ndebris-budget 5000\n"); },
        "debris-budget");
    {
        // Effects scalability (ADR 0053) scales the FX pools from the project's own values.
        scene::ProjectSettingsAsset pools;
        pools.maxTracers = 12;
        pools.maxFlashParts = 6;
        pools.maxParticles = 288;
        pools.maxDecals = 64;
        pools.maxEffectLights = 0;
        gameplay::GameplayContent content(pools);
        content.setEffectPoolScale(0.25f);
        require(content.settings().maxTracers == 3 && content.settings().maxFlashParts == 2 &&
                    content.settings().maxParticles == 72 && content.settings().maxDecals == 16 &&
                    content.settings().maxEffectLights == 0,
                "Low scales the FX pools and keeps a disabled pool disabled");
        content.setEffectPoolScale(2.0f);
        require(content.settings().maxParticles == 576 && content.settings().maxTracers == 24,
                "scaling is relative to the project values, not compounded");
        content.setEffectPoolScale(1.0f);
        require(content.settings().maxTracers == 12 && content.settings().maxParticles == 288 &&
                    content.settings().maxDecals == 64,
                "scale 1 restores the project pools");
        content.setEffectPoolScale(0.001f);
        require(content.settings().maxTracers == 1 && content.settings().maxDecals == 1,
                "a pool that is on never scales to zero");
    }
    require(scene::legacySurfaceMaterialPath(3) == "physics/materials/metal.fpsphysmat" &&
                scene::legacySurfaceMaterialPath(0).empty() &&
                scene::legacySurfaceMaterialPath(42).empty() &&
                scene::legacyDestructionPresetPath(4) == "destruction/wood.fpsdestruct",
            "legacy ids map to the documented asset paths");
}

void resourceIdentityAndRegistry(const std::filesystem::path &assets) {
    resources::ResourceManager manager(assets);
    const auto id = manager.identify(resources::ResourceKind::PhysicalMaterial,
                                     "physics/materials/wood.fpsphysmat");
    require(id.value == "physmat://physics/materials/wood.fpsphysmat",
            "physical materials have a stable resource identity");
    const auto effect = manager.loadText(resources::ResourceKind::Effect, "fx/explosion.fpsfx");
    require(effect && effect.info.id.value == "fx://fx/explosion.fpsfx",
            "effects load as text snapshots through the resource cache");
    const auto characterAsset =
        manager.loadText(resources::ResourceKind::Character, "characters/mannequin.fpschar");
    require(characterAsset &&
                characterAsset.info.id.value == "character://characters/mannequin.fpschar",
            "characters load as text snapshots with a stable identity");
    const auto weaponAsset =
        manager.loadText(resources::ResourceKind::Weapon, "weapons/m4.fpsweapon");
    require(weaponAsset && weaponAsset.info.id.value == "weapon://weapons/m4.fpsweapon",
            "weapons load as text snapshots with a stable identity");
    const auto wrong = manager.loadText(resources::ResourceKind::SoundCue, "fx/explosion.fpsfx");
    require(!wrong && wrong.info.diagnostic.code == resources::ResourceError::UnsupportedFormat,
            "a mismatched extension is rejected");
    resources::AssetRegistry registry(manager, assets);
    registry.scan();
    std::size_t content = 0;
    for (const auto &asset : registry.assets())
        content += asset.kind == resources::ResourceKind::PhysicalMaterial ||
                           asset.kind == resources::ResourceKind::Effect ||
                           asset.kind == resources::ResourceKind::SoundCue ||
                           asset.kind == resources::ResourceKind::DestructionPreset ||
                           asset.kind == resources::ResourceKind::ProjectSettings ||
                           asset.kind == resources::ResourceKind::Character ||
                           asset.kind == resources::ResourceKind::Weapon
                       ? 1
                       : 0;
    require(content >= 40, "the registry inventories the shipped gameplay content");
    for (const auto &issue : registry.validate()) {
        const bool contentIssue =
            issue.assetId.rfind("physmat://", 0) == 0 || issue.assetId.rfind("fx://", 0) == 0 ||
            issue.assetId.rfind("cue://", 0) == 0 || issue.assetId.rfind("destruct://", 0) == 0 ||
            issue.assetId.rfind("settings://", 0) == 0 ||
            issue.assetId.rfind("character://", 0) == 0 || issue.assetId.rfind("weapon://", 0) == 0;
        require(!contentIssue,
                "shipped content validates: " + issue.assetId + ": " + issue.message);
    }
}

void contentLibraryAndPenetration(const std::filesystem::path &assets) {
    // A missing reference is reported, never fatal.
    TemporaryRoot root;
    resources::ResourceManager emptyProject(root.path);
    std::vector<scene::Entity> entities(1);
    entities[0].collider.physicalMaterial = "physics/materials/missing.fpsphysmat";
    std::vector<std::string> diagnostics;
    auto missing = gameplay::loadGameplayContent(emptyProject, entities, {}, diagnostics);
    require(diagnostics.size() == 1 && missing->materialCount() == 0 &&
                missing->defaultMaterial() == 0,
            "missing assets produce one diagnostic and an unresolved handle");
    {
        std::ofstream settings(root.path / scene::projectSettingsFile, std::ios::binary);
        settings << "fps-project-settings 1\nmax-particles 99999\n";
    }
    resources::ResourceManager badSettings(root.path);
    diagnostics.clear();
    const auto fallback = gameplay::loadGameplayContent(badSettings, {}, {}, diagnostics);
    require(diagnostics.size() == 1 && fallback->settings() == scene::ProjectSettingsAsset{},
            "invalid project settings fall back to engine defaults with a diagnostic");

    // Penetration comes from the hit surface's material: a thin glass pane lets a shot through to
    // the target behind it with reduced damage; a concrete wall stops it.
    resources::ResourceManager manager(assets);
    diagnostics.clear();
    std::vector<scene::Entity> world;
    scene::Entity floor;
    floor.id = 1;
    floor.transform = {{0, -.5f, 0}, {40, 1, 40}, {}};
    floor.collider.physicalMaterial = "physics/materials/concrete.fpsphysmat";
    world.push_back(floor);
    scene::Entity pane;
    pane.id = 2;
    pane.transform = {{0, 1.6f, -3}, {2, 2, .04f}, {}};
    pane.collider.physicalMaterial = "physics/materials/glass.fpsphysmat";
    world.push_back(pane);
    scene::Entity target;
    target.id = 3;
    target.transform = {{0, 1.2f, -6}, {3, 3, .25f}, {}};
    target.collider.target = 1;
    target.target = 1;
    world.push_back(target);
    scene::Entity wall = pane;
    wall.id = 4;
    wall.transform = {{8, 1.6f, -3}, {2, 2, .3f}, {}};
    wall.collider.physicalMaterial = "physics/materials/concrete.fpsphysmat";
    world.push_back(wall);
    const auto content = gameplay::loadGameplayContent(manager, world, {}, diagnostics);
    require(diagnostics.empty(), "materials load");
    scene::WeaponComponent weapon;
    weapon.damage = 40;
    gameplay::Player player(world, {}, weapon, {}, content);
    core::InputState input;
    input.setFocused(true);
    input.setAction(core::InputAction::Fire, core::ActionState{true, true, false});
    auto frame = player.advance(input, 1.0 / 30);
    require(frame.combat.shotEnds.size() == 2 && !frame.combat.shotEnds[0].continued &&
                frame.combat.shotEnds[1].continued && frame.combat.shotEnds[1].target == 1,
            "the round passes the glass pane and hits the target behind it");
    const float kept =
        content->material(content->materialHandle("physics/materials/glass.fpsphysmat"))
            ->penetrationDamage;
    require(std::abs(frame.targets.front().health - (100 - 40 * kept)) < 1e-3f &&
                content->material(frame.combat.shotEnds[0].surfaceId)->surface ==
                    scene::SurfaceType::Glass,
            "the target takes the material's remaining damage fraction");
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_gameplay_content_tests <source-assets-root>");
        physicalMaterialFormat();
        effectFormat();
        soundCueFormat();
        destructionPresetAndSettingsFormat();
        resourceIdentityAndRegistry(argv[1]);
        contentLibraryAndPenetration(argv[1]);
        std::cout << "gameplay content verified\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "gameplay content test failed: " << error.what() << '\n';
        return 1;
    }
}
