#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/property-reflection.hpp"
#include "engine/scene/scene.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *message) {
    try {
        function();
    } catch (const std::exception &error) {
        if (std::string(error.what()).find(message) != std::string::npos)
            return;
        throw std::runtime_error("wrong rejection diagnostic");
    }
    throw std::runtime_error("invalid game-object data was accepted");
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-game-object-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        if (!std::filesystem::create_directory(path))
            throw std::runtime_error("could not create game-object fixture root");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

fps::scene::GameObjectBlueprint rifleBlueprint(float damage, int magazine) {
    using namespace fps::scene;
    WeaponComponent weapon;
    weapon.weaponId = "rifle-variant";
    weapon.displayName = "Rifle Variant";
    weapon.damage = damage;
    weapon.magazine = magazine;
    return {"Rifle Variant", {weapon}};
}

void writeTestWave(const std::filesystem::path &path) {
    std::filesystem::create_directories(path.parent_path());
    std::array<std::uint8_t, 46> bytes{};
    const auto text = [&](std::size_t offset, const char *value) {
        for (std::size_t index = 0; index < 4; ++index)
            bytes[offset + index] = static_cast<std::uint8_t>(value[index]);
    };
    const auto put16 = [&](std::size_t offset, std::uint16_t value) {
        bytes[offset] = static_cast<std::uint8_t>(value);
        bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
    };
    const auto put32 = [&](std::size_t offset, std::uint32_t value) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes[offset + shift / 8] = static_cast<std::uint8_t>(value >> shift);
    };
    text(0, "RIFF");
    put32(4, static_cast<std::uint32_t>(bytes.size() - 8));
    text(8, "WAVE");
    text(12, "fmt ");
    put32(16, 16);
    put16(20, 1);
    put16(22, 1);
    put32(24, 8000);
    put32(28, 16000);
    put16(32, 2);
    put16(34, 16);
    text(36, "data");
    put32(40, 2);
    put16(44, 4096);
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output.write(reinterpret_cast<const char *>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("could not write emitter audio fixture");
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_game_object_tests <built-assets-root>");
        using namespace fps;
        TemporaryRoot fixture;
        std::filesystem::copy_file(std::filesystem::path(argv[1]) / "checker.bmp",
                                   fixture.path / "surface.bmp");
        writeTestWave(fixture.path / "audio/test.wav");

        scene::GameObjectBlueprint authored{
            "Rifle Pickup",
            {scene::MeshComponent{"", "surface.bmp", {1, .8f, .7f, 1}, 2},
             scene::ColliderComponent{scene::ColliderShape::Box, scene::ColliderMotion::Static,
                                      true, true},
             scene::WeaponComponent{"rifle-pickup", "Rifle Pickup", scene::WeaponFireMode::Hitscan,
                                    35, .15f, 12, 36, 1.25f, 90}}};
        auto &physicsMaterial = std::get<scene::ColliderComponent>(authored.components[1]);
        physicsMaterial.friction = .65f;
        physicsMaterial.restitution = .3f;
        physicsMaterial.physicalMaterial = "physics/materials/wood.fpsphysmat";
        physicsMaterial.layer = 4;
        physicsMaterial.mask = 5;
        physicsMaterial.massKg = 42.5f;
        physicsMaterial.linearDamping = 1.5f;
        physicsMaterial.angularDamping = .75f;
        physicsMaterial.enableGravity = false;
        physicsMaterial.dragCoefficient = .47f;
        physicsMaterial.initialVelocityX = 4;
        physicsMaterial.initialVelocityY = -1.5f;
        physicsMaterial.initialVelocityZ = 900;
        require(scene::validate(authored).empty(), "valid typed composition must validate");
        {
            auto badMass = authored;
            std::get<scene::ColliderComponent>(badMass.components[1]).massKg = .001f;
            auto badDamping = authored;
            std::get<scene::ColliderComponent>(badDamping.components[1]).linearDamping = 11;
            require(!scene::validate(badMass).empty() && !scene::validate(badDamping).empty(),
                    "collider mass and damping outside supported ranges must not validate");
            auto badDrag = authored;
            std::get<scene::ColliderComponent>(badDrag.components[1]).dragCoefficient = 5.5f;
            auto badVelocity = authored;
            std::get<scene::ColliderComponent>(badVelocity.components[1]).initialVelocityY = -1001;
            require(
                !scene::validate(badDrag).empty() && !scene::validate(badVelocity).empty(),
                "collider drag and initial velocity outside supported ranges must not validate");
        }
        const auto assetPath = fixture.path / "rifle.fpsobj";
        scene::saveGameObjectBlueprint(assetPath, authored);

        resources::ResourceManager manager(fixture.path);
        const auto *weaponType = scene::propertyType("weapon");
        require(weaponType && weaponType->fieldCount == 37 &&
                    std::string(weaponType->fields[0].name) == "id" &&
                    weaponType->fields[3].minimum == 0.000001 &&
                    weaponType->fields[3].maximum == 1000.0 &&
                    weaponType->fields[2].enumValueCount == 2 &&
                    std::string(weaponType->fields[2].enumValues[0].name) == "hitscan",
                "weapon descriptors must expose field types, ranges, category and enum metadata");
        require(scene::propertyType("mesh")->fieldCount == 5 &&
                    scene::propertyType("collider")->fieldCount == 17 &&
                    scene::propertyType("animation")->fieldCount == 4 &&
                    scene::propertyType("audio-emitter")->fieldCount == 8 &&
                    scene::propertyType("script")->fieldCount == 1,
                "all supported GameObject component fields must be registered");
        const auto *colliderType = scene::propertyType("collider");
        require(colliderType->fields[4].minimum == 0.0 && colliderType->fields[4].maximum == 4.0 &&
                    colliderType->fields[5].maximum == 1.0,
                "collider material fields must expose reflected safety ranges");
        auto reflectedCollider = scene::GameObjectComponent{scene::ColliderComponent{}};
        require(scene::setProperty(reflectedCollider, "friction", .8) &&
                    scene::setProperty(reflectedCollider, "physical-material",
                                       std::string("physics/materials/wood.fpsphysmat")) &&
                    !scene::setProperty(reflectedCollider, "restitution", 1.1) &&
                    !scene::setProperty(reflectedCollider, "layer", std::int64_t{3}),
                "reflected collider material values must enforce ranges and single-bit layers");
        auto invalidMaterial = authored;
        std::get<scene::ColliderComponent>(invalidMaterial.components[1]).friction = -0.1f;
        require(!scene::validate(invalidMaterial).empty(),
                "Blueprint validation must reject out-of-range physics materials");
        auto reflectedWeapon = scene::GameObjectComponent{scene::WeaponComponent{}};
        require(scene::setProperty(reflectedWeapon, "damage", 75.0) &&
                    std::get<scene::WeaponComponent>(reflectedWeapon).damage == 75.0f &&
                    !scene::setProperty(reflectedWeapon, "damage", 1001.0) &&
                    !scene::setProperty(reflectedWeapon, "missing-field", 1.0),
                "generic property assignment must enforce descriptor ranges and unknown fields");
        const scene::AudioEmitterComponent emitterDefaults;
        require(emitterDefaults.audioResource.empty() && emitterDefaults.gain == 1 &&
                    !emitterDefaults.loop && emitterDefaults.minimumDistance == 1 &&
                    emitterDefaults.maximumDistance == 50 &&
                    emitterDefaults.bus == scene::AudioEmitterBus::Ambient &&
                    emitterDefaults.attenuationCurve ==
                        scene::AudioAttenuationCurve::InverseDistance,
                "AudioEmitterComponent must expose safe explicit authoring defaults");
        scene::GameObjectBlueprint animatedBlueprint{
            "Animated Flag",
            {scene::MeshComponent{"imports/flag.fpsmesh"},
             scene::AnimationComponent{"wave", 1.25f, true}}};
        require(scene::validate(animatedBlueprint).empty(),
                "typed AnimationComponent values must validate in a Blueprint");
        scene::saveGameObjectBlueprint(fixture.path / "animated.fpsobj", animatedBlueprint);
        const auto reloadedAnimation = scene::loadGameObjectBlueprint(manager, "animated.fpsobj");
        require(reloadedAnimation == animatedBlueprint &&
                    scene::propertyType("animation") != nullptr,
                "AnimationComponent schema and values must survive Blueprint serialization");
        scene::GameObjectBlueprint graphAnimation{
            "Graph Flag",
            {scene::MeshComponent{"imports/flag.fpsmesh"},
             scene::AnimationComponent{"", 1, true, "graphs/flag.fpanim"}}};
        require(scene::validate(graphAnimation).empty(),
                "AnimationComponent must accept a valid project-relative graph assignment");
        const auto scriptGraphPath = fixture.path / "graphs/target.fpsgraph";
        std::filesystem::create_directories(scriptGraphPath.parent_path());
        {
            std::ofstream graph(scriptGraphPath);
            graph << "fps-graph 1\nnode 1 event \"OnHit\" bool \"false\" 1 \"then\" exec 1 0\n";
        }
        scene::GameObjectBlueprint scriptedBlueprint{
            "Scripted Target", {scene::ScriptComponent{"graphs/target.fpsgraph"}}};
        require(scene::validate(scriptedBlueprint).empty(),
                "ScriptComponent must accept a project-relative .fpsgraph assignment");
        scene::saveGameObjectBlueprint(fixture.path / "scripted.fpsobj", scriptedBlueprint);
        require(scene::loadGameObjectBlueprint(manager, "scripted.fpsobj") == scriptedBlueprint,
                "ScriptComponent must survive reflected Blueprint round-trip");
        auto invalidScript = scriptedBlueprint;
        std::get<scene::ScriptComponent>(invalidScript.components.front()).graphResource =
            "../outside.fpsgraph";
        require(!scene::validate(invalidScript).empty(),
                "ScriptComponent must reject graph paths escaping the project");
        auto invalidAnimation = animatedBlueprint;
        std::get<scene::AnimationComponent>(invalidAnimation.components[1]).playbackSpeed = 20;
        require(!scene::validate(invalidAnimation).empty(),
                "AnimationComponent must reject unsafe playback speeds");
        scene::GameObjectBlueprint emitterBlueprint{
            "Looping Prop",
            {scene::AudioEmitterComponent{"audio/test.wav", .65f, true, 2, 18,
                                          scene::AudioEmitterBus::Sfx,
                                          scene::AudioAttenuationCurve::Linear, 20}}};
        require(scene::validate(emitterBlueprint).empty(),
                "valid typed AudioEmitterComponent values must validate");
        scene::saveGameObjectBlueprint(fixture.path / "emitter.fpsobj", emitterBlueprint);
        const auto reloadedEmitter = scene::loadGameObjectBlueprint(manager, "emitter.fpsobj");
        const auto audioId = manager.identify(resources::ResourceKind::Audio, "audio/test.wav");
        const auto resolvedEmitter = scene::resolveGameObjectInstance(manager, "emitter.fpsobj");
        const auto emitterInfo = manager.inspect(
            manager.identify(resources::ResourceKind::GameObject, "emitter.fpsobj"));
        require(
            reloadedEmitter == emitterBlueprint && resolvedEmitter.components.size() == 1 &&
                std::get<scene::AudioEmitterComponent>(resolvedEmitter.components.front()) ==
                    std::get<scene::AudioEmitterComponent>(emitterBlueprint.components.front()) &&
                std::find(emitterInfo.dependencies.begin(), emitterInfo.dependencies.end(),
                          audioId) != emitterInfo.dependencies.end(),
            "emitter resource, authored property values and ResourceManager dependency must "
            "resolve");
        {
            std::ofstream legacy(fixture.path / "legacy-emitter.fpsobj", std::ios::binary);
            legacy << "fps-game-object 1\nname \"Legacy Emitter\"\n"
                      "component audio-emitter\naudio \"audio/test.wav\"\ngain 1\nloop 0\n"
                      "minimum-distance 1\nmaximum-distance 50\nendcomponent\n";
        }
        const auto legacyEmitter = scene::loadGameObjectBlueprint(manager, "legacy-emitter.fpsobj");
        const auto legacySettings =
            std::get<scene::AudioEmitterComponent>(legacyEmitter.components.front());
        require(legacySettings.bus == scene::AudioEmitterBus::Ambient &&
                    legacySettings.attenuationCurve ==
                        scene::AudioAttenuationCurve::InverseDistance &&
                    legacySettings.priority == 0,
                "existing version-1 emitter records must load with behavior-preserving defaults");
        auto invalidEmitter = emitterBlueprint;
        std::get<scene::AudioEmitterComponent>(invalidEmitter.components.front()).maximumDistance =
            1;
        require(!scene::validate(invalidEmitter).empty(),
                "invalid AudioEmitterComponent distance values must be rejected");
        const auto composed = scene::resolveGameObjectInstance(manager, "rifle.fpsobj");
        const auto blueprintId =
            manager.identify(resources::ResourceKind::GameObject, "rifle.fpsobj");
        const auto textureId = manager.identify(resources::ResourceKind::Image, "surface.bmp");
        const auto info = manager.inspect(blueprintId);
        require(
            info.state == resources::ResourceState::Ready && info.revision == 1 &&
                std::find(info.dependencies.begin(), info.dependencies.end(), textureId) !=
                    info.dependencies.end(),
            "Blueprint identity, Ready lifecycle and mesh-resource dependency must use manager");
        resources::ResourceManager reopenedManager(fixture.path);
        const auto reopened = scene::resolveGameObjectInstance(reopenedManager, "rifle.fpsobj");
        const auto reopenedInfo = reopenedManager.inspect(blueprintId);
        require(reopened.displayName == "Rifle Pickup" &&
                    std::find(reopenedInfo.dependencies.begin(), reopenedInfo.dependencies.end(),
                              textureId) != reopenedInfo.dependencies.end(),
                "Blueprint identity and resource dependencies must persist across manager restart");
        require(composed.components.size() == 3 &&
                    std::get<scene::WeaponComponent>(composed.components[2]).damage == 35,
                "runtime resolution must reproduce the serialized typed component composition");
        const auto resolvedMaterial = std::get<scene::ColliderComponent>(composed.components[1]);
        require(resolvedMaterial == physicsMaterial,
                "collider material and filter fields must survive Blueprint serialization");
        {
            std::ofstream legacy(fixture.path / "legacy-collider.fpsobj", std::ios::binary);
            legacy << "fps-game-object 1\nname \"Legacy Collider\"\ncomponent collider\n"
                      "shape 1\nmotion 0\ncollision 1\nquery 1\nendcomponent\n";
        }
        resources::ResourceManager legacyManager(fixture.path);
        const auto legacyCollider =
            scene::loadGameObjectBlueprint(legacyManager, "legacy-collider.fpsobj");
        const auto legacyMaterial =
            std::get<scene::ColliderComponent>(legacyCollider.components.front());
        require(legacyMaterial.friction == .2f && legacyMaterial.restitution == 0 &&
                    legacyMaterial.physicalMaterial.empty() && legacyMaterial.layer == 1 &&
                    legacyMaterial.mask == 0xffffffffu && legacyMaterial.massKg == 0 &&
                    legacyMaterial.linearDamping == .05f && legacyMaterial.angularDamping == .05f &&
                    legacyMaterial.enableGravity && legacyMaterial.dragCoefficient == 0 &&
                    legacyMaterial.initialVelocityX == 0 && legacyMaterial.initialVelocityY == 0 &&
                    legacyMaterial.initialVelocityZ == 0,
                "legacy collider records must load with behavior-preserving physics defaults");

        scene::Scene instances;
        const auto entity = instances.create("Rifle", {{2, 3, 4}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1,
                                             0, scene::disabledCollider());
        scene::GameObjectOverrides overrides;
        overrides.weapon = scene::WeaponComponentOverrides{.damage = 55.0f, .magazine = 8};
        instances.setGameObjectInstance(entity, "rifle.fpsobj", overrides);
        const auto scenePath = fixture.path / "instance.fps";
        instances.save(scenePath);
        const auto loadedScene = scene::Scene::load(scenePath);
        require(loadedScene.sameContent(instances) &&
                    loadedScene.find(entity)->transform.position.x == 2 &&
                    loadedScene.find(entity)->gameObject &&
                    loadedScene.find(entity)->gameObject->blueprintResource == "rifle.fpsobj",
                "scene must preserve stable instance identity, Blueprint reference and transform");
        const auto resolvedOverride =
            scene::resolveGameObjectInstance(manager, *loadedScene.find(entity));
        require(
            resolvedOverride.entity.transform.position.x == 2 && resolvedOverride.entity.mesh &&
                resolvedOverride.entity.textureAsset == "surface.bmp" &&
                resolvedOverride.entity.collider.shape == scene::ColliderShape::Box &&
                std::get<scene::WeaponComponent>(resolvedOverride.composition.components[2])
                        .damage == 55 &&
                std::get<scene::WeaponComponent>(resolvedOverride.composition.components[2])
                        .magazine == 8,
            "scene instance identity/Transform and sparse typed overrides must resolve together");
        require(resolvedOverride.entity.collider.friction == .65f &&
                    resolvedOverride.entity.collider.restitution == .3f &&
                    resolvedOverride.entity.collider.physicalMaterial ==
                        "physics/materials/wood.fpsphysmat" &&
                    resolvedOverride.entity.collider.layer == 4 &&
                    resolvedOverride.entity.collider.mask == 5 &&
                    resolvedOverride.entity.collider.massKg == 42.5f &&
                    resolvedOverride.entity.collider.linearDamping == 1.5f &&
                    resolvedOverride.entity.collider.angularDamping == .75f &&
                    !resolvedOverride.entity.collider.enableGravity &&
                    resolvedOverride.entity.collider.dragCoefficient == .47f &&
                    resolvedOverride.entity.collider.initialVelocity.y == -1.5f &&
                    resolvedOverride.entity.collider.initialVelocity.z == 900,
                "runtime instance resolution must carry material and query-layer metadata");

        auto second = rifleBlueprint(70, 5);
        const auto secondPath = fixture.path / "second.fpsobj";
        scene::saveGameObjectBlueprint(secondPath, second);
        const auto secondWeapon = scene::loadWeaponComponent(manager, "second.fpsobj");
        require(secondWeapon.damage == 70 && secondWeapon.magazine == 5,
                "multiple Blueprint variants must resolve into the shared WeaponComponent type");

        auto invalid = authored;
        std::get<scene::WeaponComponent>(invalid.components.back()).damage = -1;
        require(!scene::validate(invalid).empty(),
                "negative damage must produce validation errors");
        rejects([&] { scene::saveGameObjectBlueprint(fixture.path / "invalid.fpsobj", invalid); },
                "weapon.damage");
        auto invalidReference = authored;
        std::get<scene::MeshComponent>(invalidReference.components.front()).meshResource =
            "../escape.fpsmesh";
        require(!scene::validate(invalidReference).empty(),
                "out-of-project resource references must be rejected during validation");
        auto sourceMesh = scene::GameObjectBlueprint{
            "GLB Source", {scene::MeshComponent{"third-party/kenney/crate-small.glb"}}};
        require(scene::validate(sourceMesh).empty(),
                "ResourceManager-backed static GLB source meshes must be valid Blueprint assets");
        std::get<scene::MeshComponent>(sourceMesh.components.front()).meshResource =
            "third-party/kenney/crate.gltf";
        require(scene::validate(sourceMesh).empty(),
                "ResourceManager-backed static glTF source meshes must be valid Blueprint assets");
        std::get<scene::MeshComponent>(sourceMesh.components.front()).meshResource =
            "third-party/kenney/crate.obj";
        require(!scene::validate(sourceMesh).empty(),
                "unsupported source-mesh formats must remain rejected");
        rejects([&] { instances.setGameObjectInstance(entity, "../outside.fpsobj"); },
                "outside project root");
        scene::GameObjectOverrides badOverrides;
        badOverrides.weapon = scene::WeaponComponentOverrides{.damage = -5.0f};
        rejects([&] { instances.setGameObjectInstance(entity, "rifle.fpsobj", badOverrides); },
                "supported finite ranges");

        {
            std::ofstream malformed(fixture.path / "future.fpsobj", std::ios::binary);
            malformed << "fps-game-object 12\nname \"Future\"\n";
        }
        rejects([&] { scene::loadGameObjectBlueprint(manager, "future.fpsobj"); },
                "unsupported version 12 for fps-game-object; expected 1..11");
        const auto futureId =
            manager.identify(resources::ResourceKind::GameObject, "future.fpsobj");
        require(manager.inspect(futureId).state == resources::ResourceState::Failed,
                "unknown serialized versions must fail the Blueprint resource lifecycle");
        {
            std::ofstream unknown(fixture.path / "unknown.fpsobj", std::ios::binary);
            unknown << "fps-game-object 1\nname \"Unknown\"\ncomponent door\n";
        }
        rejects([&] { scene::loadGameObjectBlueprint(manager, "unknown.fpsobj"); },
                "unknown component type");
        {
            std::ofstream unknownField(fixture.path / "unknown-field.fpsobj", std::ios::binary);
            unknownField << "fps-game-object 1\nname \"Unknown Field\"\ncomponent weapon\n"
                            "not-a-property 1\n";
        }
        rejects([&] { scene::loadGameObjectBlueprint(manager, "unknown-field.fpsobj"); },
                "unknown field 'not-a-property'");

        const auto legacyAsset = std::filesystem::path(argv[1]) / "test-rifle.fpsobj";
        const auto copiedLegacy = fixture.path / "legacy.fpsobj";
        std::filesystem::copy_file(legacyAsset, copiedLegacy);
        const auto legacyBlueprint = scene::loadGameObjectBlueprint(manager, "legacy.fpsobj");
        const auto compatibilityPath = fixture.path / "compatibility-round-trip.fpsobj";
        scene::saveGameObjectBlueprint(compatibilityPath, legacyBlueprint);
        const auto readBytes = [](const std::filesystem::path &path) {
            std::ifstream input(path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(input),
                               std::istreambuf_iterator<char>());
        };
        require(readBytes(copiedLegacy).starts_with("fps-game-object 7\n") &&
                    readBytes(compatibilityPath).starts_with("fps-game-object 11\n") &&
                    scene::loadGameObjectBlueprint(manager, "compatibility-round-trip.fpsobj") ==
                        legacyBlueprint,
                "v7 Blueprints must migrate to v10 and retain their typed components on save");

        scene::PostProcessVolumeComponent volume;
        volume.mode = scene::PostProcessVolumeMode::Unbound;
        volume.priority = 12;
        volume.blendWeight = .65f;
        volume.overrides = scene::PostProcessFieldExposure | scene::PostProcessFieldTonemapper |
                           scene::PostProcessFieldVignette;
        volume.exposure = 1.75f;
        volume.tonemapper = 2;
        volume.vignette = .4f;
        scene::GameObjectBlueprint volumeBlueprint{"Volume", {volume}};
        scene::saveGameObjectBlueprint(fixture.path / "volume.fpsobj", volumeBlueprint);
        require(scene::loadGameObjectBlueprint(manager, "volume.fpsobj") == volumeBlueprint,
                ".fpsobj v10 must round-trip generic post-process volume data and override fields");

        const auto missing = manager.loadGameObject("missing.fpsobj");
        require(missing.info.state == resources::ResourceState::Missing &&
                    !missing.info.diagnostic.describe().empty(),
                "missing Blueprint resources must be distinguishable and actionable");

        scene::GameObjectBlueprint dependent{"Textured Prop",
                                             {scene::MeshComponent{"", "late-texture.bmp"}}};
        scene::saveGameObjectBlueprint(fixture.path / "dependent.fpsobj", dependent);
        rejects([&] { scene::resolveGameObjectInstance(manager, "dependent.fpsobj"); },
                "texture dependency unavailable");
        const auto dependentId =
            manager.identify(resources::ResourceKind::GameObject, "dependent.fpsobj");
        require(manager.inspect(dependentId).state == resources::ResourceState::Failed,
                "unavailable component resources must fail the owning Blueprint lifecycle");
        require(manager.inspect(dependentId).diagnostic.code ==
                    resources::ResourceError::DependencyMissing,
                "missing component resources must produce a dependency diagnostic code");
        std::filesystem::copy_file(std::filesystem::path(argv[1]) / "checker.bmp",
                                   fixture.path / "late-texture.bmp");
        const auto recovered = scene::resolveGameObjectInstance(manager, "dependent.fpsobj");
        require(recovered.displayName == "Textured Prop" &&
                    manager.inspect(dependentId).state == resources::ResourceState::Ready,
                "restoring a referenced asset must recover Blueprint resolution");

        auto reloadedDefinition = authored;
        std::get<scene::WeaponComponent>(reloadedDefinition.components.back()).damage = 37;
        scene::saveGameObjectBlueprint(assetPath, reloadedDefinition);
        const auto revisionBefore = manager.inspect(blueprintId).revision;
        require(manager.reloadGameObject("rifle.fpsobj") &&
                    scene::loadWeaponComponent(manager, "rifle.fpsobj").damage == 37 &&
                    manager.inspect(blueprintId).revision > revisionBefore,
                "explicit ResourceManager reload must provide the changed typed definition");
        std::cout << "Game-object Blueprint serialization, typed validation, resource lifecycle, "
                     "dependencies, scene instances, overrides and composition passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
