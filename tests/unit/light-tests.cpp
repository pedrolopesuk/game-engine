// ADR 0050/0051/0053: light components (scene v18 + .fpsobj v6 + migrations), Sound Emitter
// records, sun override, per-frame light selection and falloff, transient effect lights (.fpsfx v2)
// and the editor's icon hit-testing.
#include "engine/renderer/cascades.hpp"
#include "engine/renderer/lighting.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/scene-lights.hpp"
#include "engine/scene/scene.hpp"
#include "engine/vfx/effects.hpp"
#include "projects/fps-editor/multi-edit.hpp"
#include "projects/fps-editor/shape-actors.hpp"
#include "projects/fps-editor/viewport-icons.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {

using namespace fps;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *cause) {
    try {
        function();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(cause) != std::string::npos,
                std::string("wrong rejection; wanted '") + cause + "', got: " + error.what());
        return;
    }
    throw std::runtime_error(std::string("invalid data was accepted; expected ") + cause);
}

bool near(float a, float b, float tolerance = 1e-4f) {
    return std::abs(a - b) <= tolerance;
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-light-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        require(std::filesystem::create_directory(path), "new fixture root required");
    }
    ~TemporaryRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void write(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << text;
}

std::string read(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

scene::Collider noCollider() {
    return scene::disabledCollider();
}

void sceneFormat(const TemporaryRoot &root) {
    scene::Scene level;
    const auto lamp =
        level.create("Lamp", {{1, 2, 3}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0, noCollider());
    scene::LightComponent spot;
    spot.type = scene::LightType::Spot;
    spot.color = {1, .5f, .25f, 1};
    spot.intensity = 42.5f;
    spot.radius = 9;
    spot.sourceRadius = .2f;
    spot.innerConeDegrees = 15;
    spot.outerConeDegrees = 30;
    level.find(lamp)->light = spot;
    const auto speaker =
        level.create("Speaker", {{0, 1, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0, noCollider());
    scene::AudioEmitterComponent emitter;
    emitter.audioResource = "audio/hum.wav";
    emitter.gain = .5f;
    emitter.loop = true;
    emitter.minimumDistance = 2;
    emitter.maximumDistance = 20;
    emitter.bus = scene::AudioEmitterBus::Sfx;
    emitter.attenuationCurve = scene::AudioAttenuationCurve::Linear;
    emitter.priority = 3;
    level.find(speaker)->audio = emitter;
    level.create("Plain", {}, true, {1, 1, 1, 1}, 1, 0);
    const auto path = root.path / "lights.fps";
    level.save(path);
    const auto text = read(path);
    require(text.rfind("fps-scene 22\n", 0) == 0, "scenes save as version 22");
    require(text.find("\nlight 1 2 1 1 0.5 0.25 42.5 9 0.200000003 15 30 0 0.5 0.5 0 0 0.07") !=
                std::string::npos,
            "a spot light record must follow collider-overrides and end with the v17 fields");
    require(text.find("\nlight 0\naudio 1 \"audio/hum.wav\" 0.5 1 2 20 0 1 3\nplayer-start 0 -1\n"
                      "post-process-volume 0\nend\n") != std::string::npos,
            "an audio record must follow the light record");
    const auto loaded = scene::Scene::load(path);
    require(loaded.sameContent(level), "light and audio records must round-trip");
    require(loaded.find(lamp)->light == spot && loaded.find(speaker)->audio == emitter &&
                !loaded.find(3)->light && !loaded.find(3)->audio,
            "round-tripped components must keep every field");

    // v15 migration: no light/audio records, so every entity inherits (nullopt).
    const std::string v15 =
        "fps-scene 15\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\nmesh 1 1 1 1 1 1 0\n"
        "collider 1 0 1 1 0 0.2 0 1 4294967295 0 0.05 0.05 1 0 0 0 0\nparent 0\nasset \"\"\n"
        "texture \"\"\ngameobject \"\"\nweapon-overrides 0\neditor 0\ndestructible 0\n"
        "explosive 0\nphysical-material \"\"\ncollider-overrides 0\nend\n";
    write(root.path / "v15.fps", v15);
    const auto migrated = scene::Scene::load(root.path / "v15.fps");
    require(migrated.find(4) && !migrated.find(4)->light && !migrated.find(4)->audio &&
                std::count_if(migrated.entities().begin(), migrated.entities().end(),
                              [](const auto &entity) {
                                  return entity.postProcessVolume &&
                                         entity.postProcessVolume->mode ==
                                             scene::PostProcessVolumeMode::Unbound;
                              }) == 1,
            "v15 scenes migrate to no light and no audio");

    const auto v16 = [&](const std::string &light, const std::string &audio) {
        std::string body = v15;
        body.replace(0, std::string("fps-scene 15").size(), "fps-scene 16");
        body.replace(body.find("collider-overrides 0\nend\n"),
                     std::string("collider-overrides 0\nend\n").size(),
                     "collider-overrides 0\n" + light + "\n" + audio + "\nend\n");
        return body;
    };
    write(root.path / "bad-cone.fps", v16("light 1 2 1 1 1 1 10 5 0 40 30 0", "audio 0"));
    rejects([&] { (void)scene::Scene::load(root.path / "bad-cone.fps"); }, "outer-cone");
    write(root.path / "bad-type.fps", v16("light 1 7 1 1 1 1 10 5 0 20 30 0", "audio 0"));
    rejects([&] { (void)scene::Scene::load(root.path / "bad-type.fps"); }, "malformed light");
    write(root.path / "bad-sun.fps", v16("light 1 0 1 1 1 1 40 5 0 20 30 1", "audio 0"));
    rejects([&] { (void)scene::Scene::load(root.path / "bad-sun.fps"); }, "intensity");
    write(root.path / "bad-audio.fps",
          v16("light 0", "audio 1 \"audio/hum.wav\" 0.5 1 30 20 0 0 0"));
    rejects([&] { (void)scene::Scene::load(root.path / "bad-audio.fps"); }, "distance");
    write(root.path / "missing-audio.fps", v16("light 0", ""));
    rejects([&] { (void)scene::Scene::load(root.path / "missing-audio.fps"); }, "audio line");
}

void blueprintFormat(const TemporaryRoot &root) {
    resources::ResourceManager resources(root.path);
    scene::LightComponent light;
    light.type = scene::LightType::Point;
    light.color = {1, .62f, .32f, 1};
    light.intensity = 10;
    light.radius = 7;
    const scene::GameObjectBlueprint lamp{"Lamp", {light}};
    scene::saveGameObjectBlueprint(root.path / "lamp.fpsobj", lamp);
    const auto text = read(root.path / "lamp.fpsobj");
    require(text.rfind("fps-game-object 12\n", 0) == 0 &&
                text.find("component light\ntype 1\nenabled 1\ncolor 1 ") != std::string::npos,
            "v5 Blueprints write the light component");
    require(scene::loadGameObjectBlueprint(resources, "lamp.fpsobj") == lamp,
            "the light Blueprint round-trips");
    write(root.path / "old.fpsobj",
          "fps-game-object 3\nname \"Old\"\ncomponent light\nintensity 2\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "old.fpsobj"); },
            "requires fps-game-object version 4");
    write(root.path / "v3.fpsobj", "fps-game-object 3\nname \"Plain\"\ncomponent explosive\n"
                                   "radius 2\nendcomponent\n");
    require(scene::loadGameObjectBlueprint(resources, "v3.fpsobj").components.size() == 1,
            "v3 Blueprints migrate to v5 unchanged");
    write(root.path / "two.fpsobj", "fps-game-object 5\nname \"Two\"\ncomponent light\n"
                                    "endcomponent\ncomponent light\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "two.fpsobj"); },
            "component.light");
    write(root.path / "hot.fpsobj", "fps-game-object 5\nname \"Hot\"\ncomponent light\ntype 0\n"
                                    "intensity 50\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "hot.fpsobj"); },
            "light.intensity");

    // Instances inherit the Blueprint light unless they carry their own (override) record.
    scene::Scene level;
    const auto inherited = level.create("A", {{0, 3, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
    level.setGameObjectInstance(inherited, "lamp.fpsobj");
    const auto overridden = level.create("B", {{2, 3, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
    level.setGameObjectInstance(overridden, "lamp.fpsobj");
    auto own = light;
    own.intensity = 3;
    level.find(overridden)->light = own;
    const auto a = scene::resolveGameObjectInstance(resources, *level.find(inherited)).entity;
    const auto b = scene::resolveGameObjectInstance(resources, *level.find(overridden)).entity;
    require(a.light == light && !a.mesh && a.collider.shape == scene::ColliderShape::None,
            "an instance inherits the Blueprint light and has no mesh or collider");
    require(b.light == own, "an instance light record overrides the Blueprint light");
}

void sunOverride() {
    scene::Transform down;
    const auto forward = scene::lightForward(down);
    require(near(forward.x, 0) && near(forward.y, -1) && near(forward.z, 0),
            "an unrotated light points straight down");
    scene::Transform tilted;
    tilted.rotation = {.7655f, 0, 0};
    const auto aimed = scene::lightForward(tilted);
    require(near(aimed.y, -std::cos(.7655f)) && near(aimed.z, -std::sin(.7655f)),
            "rotating about X tilts the light towards -Z");

    scene::WorldLighting world;
    std::vector<scene::Entity> entities(3);
    require(scene::effectiveWorldLighting(world, entities) == world,
            "without a Directional Light the World Settings sun is used");
    entities[1].light = scene::LightComponent{};
    entities[1].light->type = scene::LightType::Directional;
    entities[1].light->color = {1, .5f, .25f, 1};
    entities[1].light->intensity = 3;
    entities[1].light->castShadows = true;
    entities[1].transform.rotation = {.5f, 0, 0};
    entities[2].light = entities[1].light;
    entities[2].light->intensity = 9;
    const auto sun = scene::effectiveWorldLighting(world, entities);
    const auto travel = scene::lightForward(entities[1].transform);
    require(near(sun.sunDirection.x, -travel.x) && near(sun.sunDirection.y, -travel.y) &&
                near(sun.sunDirection.z, -travel.z) && sun.sunIntensity == 3 &&
                sun.sunColor.y == .5f && sun.castShadows && sun.skyAmbient.x == world.skyAmbient.x,
            "the first Directional Light drives the sun; sky/ambient stay World Settings");
    entities[1].light->enabled = false;
    require(scene::effectiveWorldLighting(world, entities).sunIntensity == 9,
            "a disabled Directional Light is skipped");
}

void selectionAndFalloff() {
    using renderer::LocalLight;
    std::vector<LocalLight> lights;
    for (int index = 0; index < 300; ++index) {
        LocalLight light;
        light.position = {static_cast<float>(index), 0, -5};
        light.intensity = 10;
        light.radius = 4;
        lights.push_back(light);
    }
    const auto selected = renderer::selectLights(lights, {0, 0, 0}, {0, 0, -1});
    require(selected.size() == renderer::maxVisibleLights, "selection is capped at 256 lights");
    require(selected.front().position.x == 0 && selected[1].position.x == 1,
            "nearest lights are the most important");
    require(std::none_of(selected.begin(), selected.end(),
                         [](const LocalLight &light) { return light.position.x >= 256; }),
            "the farthest lights are culled first");

    std::vector<LocalLight> mixed(5);
    for (auto &light : mixed) {
        light.intensity = 5;
        light.radius = 2;
        light.position = {0, 0, -3};
    }
    mixed[0].intensity = 0;           // black
    mixed[1].color = {0, 0, 0};       // black colour
    mixed[2].position = {0, 0, 10};   // sphere entirely behind the viewer
    mixed[3].position = {0, 0, 1.5f}; // behind, but its sphere reaches the viewer's side
    mixed[4].radius = std::nanf("");  // invalid
    const auto kept = renderer::selectLights(mixed, {0, 0, 0}, {0, 0, -1});
    require(kept.size() == 1 && kept.front().position.z == 1.5f,
            "black, invalid and behind-the-viewer lights are dropped");
    require(renderer::selectLights(lights, {0, 0, 0}, {0, 0, -1}, 3).size() == 3,
            "a custom limit is honoured");

    require(renderer::localLightAttenuation(4, 4, 0) == 0 &&
                renderer::localLightAttenuation(5, 4, 0) == 0,
            "falloff is exactly zero at and beyond the radius");
    const float one = renderer::localLightAttenuation(1, 100, 0);
    const float two = renderer::localLightAttenuation(2, 100, 0);
    require(near(one / two, 4, .01f), "falloff is inverse-square well inside the radius");
    require(near(renderer::localLightAttenuation(.01f, 4, .5f),
                 renderer::localLightAttenuation(.2f, 4, .5f), 1e-3f),
            "falloff is clamped inside the source radius");
    require(renderer::localLightAttenuation(3.5f, 4, 0) < renderer::localLightAttenuation(3, 4, 0),
            "the window decreases monotonically towards the radius");
    const float inner = std::cos(20 * 3.14159265f / 180);
    const float outer = std::cos(35 * 3.14159265f / 180);
    require(renderer::spotConeFactor(1, inner, outer) == 1 &&
                renderer::spotConeFactor(std::cos(40 * 3.14159265f / 180), inner, outer) == 0,
            "spot cone is full inside the inner angle and zero outside the outer angle");
    const float edge = renderer::spotConeFactor(std::cos(27.5f * 3.14159265f / 180), inner, outer);
    require(edge > 0 && edge < 1, "the cone edge blends smoothly between the angles");
}

void effectLights(const std::filesystem::path &assets) {
    const auto shipped = scene::parseEffect(read(assets / "fx/muzzle-flash.fpsfx"));
    require(shipped.lightIntensity > 0 && shipped.lightRadius > 0,
            "the shipped muzzle flash carries a transient light");
    require(scene::parseEffect(read(assets / "fx/explosion.fpsfx")).lightIntensity > 0,
            "the shipped explosion carries a transient light");
    const auto legacy = scene::parseEffect("fps-effect 1\nname \"Old\"\n");
    require(legacy.lightIntensity == 0, "v1 effects migrate without a light");
    auto withLight = legacy;
    withLight.lightIntensity = 5;
    withLight.lightRadius = 3;
    withLight.lightLifetime = .1f;
    const auto text = scene::serializeEffect(withLight);
    require(text.rfind("fps-effect 2\n", 0) == 0 && scene::parseEffect(text) == withLight,
            "v2 effects round-trip their light fields");
    rejects([] { (void)scene::parseEffect("fps-effect 2\nname \"A\"\nlight-radius 0\n"); },
            "light-radius");

    scene::ProjectSettingsAsset settings;
    settings.maxEffectLights = 2;
    auto content = std::make_shared<gameplay::GameplayContent>(settings);
    const auto handle = content->addEffect("fx/flash.fpsfx", withLight);
    vfx::EffectSystem effects(content);
    vfx::EffectSpawn request;
    request.effect = handle;
    request.position = {1, 2, 3};
    effects.spawn(request);
    const auto lightEntities = [&] {
        std::vector<scene::Entity> result;
        for (const auto &entity : effects.entities())
            if (entity.light)
                result.push_back(entity);
        return result;
    };
    auto live = lightEntities();
    require(effects.activeLights() == 1 && live.size() == 1 && !live.front().mesh &&
                live.front().light->type == scene::LightType::Point &&
                near(live.front().light->intensity, 5) && live.front().light->radius == 3 &&
                live.front().transform.position.y == 2,
            "a spawned effect adds one mesh-less point light entity at the spawn point");
    effects.advance(.05f);
    live = lightEntities();
    require(live.size() == 1 && live.front().light->intensity < 5 &&
                live.front().light->intensity > 0,
            "the transient light fades over its lifetime");
    effects.advance(.06f);
    require(effects.activeLights() == 0 && lightEntities().empty(),
            "the transient light is gone after its lifetime");
    for (int shot = 0; shot < 5; ++shot)
        effects.spawn(request);
    require(effects.activeLights() == 2, "the project setting caps live effect lights");
    effects.reset();
    require(effects.activeLights() == 0, "reset clears effect lights");
}

void iconPicking() {
    core::Camera camera;
    camera.position = {0, 1, 5};
    camera.pitch = 0;
    camera.yaw = 0;
    const editor::Viewport viewport{0, 0, 800, 600};
    std::vector<scene::Entity> entities(6);
    entities[0].id = 1; // visible mesh: no icon
    entities[0].transform.position = {0, 1, 0};
    entities[1].id = 2; // point light
    entities[1].mesh = false;
    entities[1].light = scene::LightComponent{};
    entities[1].transform.position = {0, 1, 0};
    entities[2].id = 3; // sound emitter, nearer the camera at the same screen point
    entities[2].mesh = false;
    entities[2].audio = scene::AudioEmitterComponent{};
    entities[2].transform.position = {0, 1, 2};
    entities[3].id = 4; // empty actor behind the camera
    entities[3].mesh = false;
    entities[3].transform.position = {0, 1, 9};
    entities[4].id = 5; // spot light off to the right
    entities[4].mesh = false;
    entities[4].light = scene::LightComponent{};
    entities[4].light->type = scene::LightType::Spot;
    entities[4].transform.position = {2, 1, 0};
    entities[5].id = 6;
    entities[5].mesh = false;
    entities[5].postProcessVolume = scene::PostProcessVolumeComponent{};
    entities[5].transform.position = {-2, 1, 0};
    require(!editor::iconKind(entities[0]) &&
                editor::iconKind(entities[1]) == editor::ViewportIconKind::PointLight &&
                editor::iconKind(entities[2]) == editor::ViewportIconKind::AudioEmitter &&
                editor::iconKind(entities[3]) == editor::ViewportIconKind::Actor &&
                editor::iconKind(entities[4]) == editor::ViewportIconKind::SpotLight &&
                editor::iconKind(entities[5]) == editor::ViewportIconKind::PostProcessVolume,
            "icon kinds follow light type, emitter and mesh-less actors");
    const auto icons = editor::layoutIcons(entities, camera, viewport);
    require(icons.size() == 4, "icons skip meshes and actors behind the camera");
    require(icons.front().depth >= icons.back().depth, "icons are ordered far to near");
    require(editor::pickIcon(icons, {400, 300}) == 3u,
            "overlapping icons pick the one nearest the camera");
    const auto spot =
        std::find_if(icons.begin(), icons.end(), [](const auto &icon) { return icon.id == 5; });
    require(spot != icons.end() && spot->centre.x > 400, "the spot icon projects to the right");
    require(editor::pickIcon(icons, {spot->centre.x + spot->half - 1, spot->centre.y}) == 5u,
            "a click inside an icon's square selects it");
    require(!editor::pickIcon(icons, {spot->centre.x + spot->half + 2, spot->centre.y}),
            "a click outside every icon picks nothing");
    const auto sphere = editor::wireSphere({0, 0, 0}, 2);
    for (const auto &circle : sphere)
        for (const auto &point : circle)
            require(near(std::sqrt(point.x * point.x + point.y * point.y + point.z * point.z), 2,
                         1e-3f),
                    "wire sphere points lie on the radius");
    scene::Transform volumeBounds{{1, 2, 3}, {2, 4, 6}, {0, 0, 0}};
    const auto box = editor::wireBox(volumeBounds);
    require(box.size() == 12 && near(box.front().first.x, 0) && near(box.front().first.y, 0) &&
                near(box.front().first.z, 0),
            "Box volume wire geometry follows the actor's transformed unit bounds");
    const auto [rim, edges] = editor::wireCone({0, 0, 0}, {0, -1, 0}, 4, 30);
    require(edges.size() == 4 && near(rim.front().y, -4 * std::cos(30 * 3.14159265f / 180), 1e-3f),
            "the cone rim sits at the attenuation radius along the spot axis");
}

void editorActors(const TemporaryRoot &root) {
    scene::Scene level;
    const auto sun = editor::createLightActor(level, scene::LightType::Directional, {0, 6, 0});
    const auto point = editor::createLightActor(level, scene::LightType::Point, {0, 2, 0});
    const auto spot = editor::createLightActor(level, scene::LightType::Spot, {1, 2, 0});
    const auto speaker = editor::createSoundEmitterActor(level, {0, 1, 0});
    const auto volume = editor::createPostProcessVolumeActor(level, {0, 2, 0});
    for (const auto id : {sun, point, spot, speaker, volume}) {
        const auto &entity = *level.find(id);
        require(!entity.mesh && entity.collider.shape == scene::ColliderShape::None &&
                    !entity.collider.collisionEnabled && editor::iconKind(entity),
                "created lights and emitters are mesh-less, collision-free and have an icon");
    }
    require(level.find(sun)->light->castShadows && level.find(sun)->light->intensity <= 16 &&
                scene::lightForward(level.find(sun)->transform).y < 0,
            "the created sun casts shadows within the sun intensity range and points down");
    require(scene::effectiveWorldLighting({}, level.entities()).castShadows,
            "a created Directional Light drives the sun");
    require(level.find(speaker)->audio && level.find(speaker)->audio->loop &&
                level.find(speaker)->audio->audioResource.empty(),
            "a created Sound Emitter loops and starts silent");
    require(level.find(volume)->postProcessVolume &&
                level.find(volume)->postProcessVolume->mode == scene::PostProcessVolumeMode::Box &&
                level.find(volume)->transform.scale.x == 4,
            "Create > Volume makes a scaled, icon-backed Box Post Process Volume");
    level.save(root.path / "created.fps");
    require(scene::Scene::load(root.path / "created.fps").sameContent(level),
            "created light and sound actors save and load");

    // Multi-edit: only the edited light field reaches the other actors.
    auto before = *level.find(point);
    auto after = before;
    after.light->intensity = 25;
    auto other = *level.find(spot);
    editor::propagateEdit(before, after, other);
    require(other.light->intensity == 25 && other.light->type == scene::LightType::Spot &&
                other.light->outerConeDegrees == level.find(spot)->light->outerConeDegrees,
            "a multi-edit copies only the edited light field");
    const scene::Entity *selected[]{level.find(point), level.find(spot), level.find(speaker)};
    const auto mixed = editor::mixedFields(selected);
    require(mixed.light.present && mixed.light.type && mixed.audio.present,
            "mixed flags report differing light presence and type");
    const auto shared = editor::sharedSections(selected);
    require(shared.light && shared.audio, "every actor can carry a light and a sound emitter");
}

// ---- ADR 0051: clustered lighting, local shadows, directional lights, sky light, occlusion ----

float unitRandom(std::uint32_t &state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
}

renderer::ClusterView clusterTestView() {
    renderer::ClusterView view; // camera at the origin looking down -Z
    view.tanHalfY = std::tan(30.0f * 3.14159265f / 180.0f);
    view.aspect = 16.0f / 9.0f;
    view.nearPlane = 0.05f;
    view.farPlane = 100;
    return view;
}

void clusteredLights() {
    const auto view = clusterTestView();

    // The exponential depth slices are monotonic, cover near..far and invert cleanly.
    require(renderer::clusterSlice(0.01f, view.nearPlane, view.farPlane) == 0 &&
                renderer::clusterSlice(view.nearPlane, view.nearPlane, view.farPlane) == 0 &&
                renderer::clusterSlice(99.9f, view.nearPlane, view.farPlane) ==
                    renderer::clusterGridZ - 1 &&
                renderer::clusterSlice(5000, view.nearPlane, view.farPlane) ==
                    renderer::clusterGridZ - 1,
            "depth slices clamp into 0..23");
    unsigned previous = 0;
    for (float depth = 0.05f; depth < 100; depth *= 1.07f) {
        const auto slice = renderer::clusterSlice(depth, view.nearPlane, view.farPlane);
        require(slice >= previous, "depth slices never decrease with depth");
        require(renderer::clusterSliceNear(slice, view.nearPlane, view.farPlane) <= depth * 1.001f,
                "a slice starts at or before every depth inside it");
        previous = slice;
    }
    require(
        near(renderer::clusterSliceNear(0, view.nearPlane, view.farPlane), view.nearPlane, 1e-6f) &&
            near(renderer::clusterSliceNear(renderer::clusterGridZ, view.nearPlane, view.farPlane),
                 view.farPlane, 1e-2f),
        "slice 0 starts at the near plane and the grid ends at the far plane");

    // 200 small lights spread over the view frustum.
    std::uint32_t seed = 12345;
    std::vector<renderer::LocalLight> lights;
    for (int index = 0; index < 200; ++index) {
        renderer::LocalLight light;
        const float depth = 4 + unitRandom(seed) * 56;
        const float halfHeight = depth * view.tanHalfY;
        const float halfWidth = halfHeight * view.aspect;
        light.position = {(unitRandom(seed) * 2 - 1) * halfWidth * 1.1f,
                          (unitRandom(seed) * 2 - 1) * halfHeight * 1.1f, -depth};
        light.radius = 1.0f + unitRandom(seed) * 1.5f;
        light.intensity = 10;
        lights.push_back(light);
    }
    renderer::ClusterGrid grid;
    renderer::assignLightsToClusters(lights, view, grid);
    require(grid.ranges.size() == renderer::clusterCount * 2u,
            "the grid has 16 x 9 x 24 clusters of (offset, count)");
    require(grid.overflow == 0 && grid.maxCount <= renderer::maxLightsPerCluster,
            "200 small lights never overflow a cluster");
    // Without clustering every pixel would loop over all 200 lights.
    require(grid.maxCount < 48, "the busiest cluster holds a small fraction of the 200 lights");
    require(grid.occupied > 0 && grid.occupied < renderer::clusterCount,
            "some clusters stay empty (they are culled entirely)");
    const double perCluster =
        static_cast<double>(grid.assignments) / static_cast<double>(grid.occupied);
    require(perCluster < 16, "occupied clusters average well under 16 lights, not 200");
    require(grid.assignments == grid.indices.size() &&
                grid.indices.size() < 200u * renderer::clusterCount / 20,
            "stored light-cluster pairs are far fewer than lights x clusters");

    // Conservative: a point inside a light's influence sphere finds the light in its cluster.
    unsigned checked = 0;
    for (std::size_t index = 0; index < lights.size(); ++index) {
        const auto &light = lights[index];
        for (int sample = 0; sample < 32; ++sample) {
            core::Vec3 offset{unitRandom(seed) * 2 - 1, unitRandom(seed) * 2 - 1,
                              unitRandom(seed) * 2 - 1};
            const float length =
                std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
            if (length < 1e-3f || length > 1)
                continue;
            const float reach = light.radius * 0.995f * length;
            const core::Vec3 point{light.position.x + offset.x / length * reach,
                                   light.position.y + offset.y / length * reach,
                                   light.position.z + offset.z / length * reach};
            const auto cluster = renderer::clusterIndexForPoint(view, point);
            if (!cluster)
                continue; // outside the frustum: no fragment can be shaded there
            ++checked;
            const auto first = grid.ranges[*cluster * 2];
            const auto count = grid.ranges[*cluster * 2 + 1];
            bool found = false;
            for (std::uint32_t entry = 0; entry < count; ++entry)
                found |= grid.indices[first + entry] == index;
            require(found, "a light must be listed in every cluster its sphere can touch");
        }
    }
    require(checked > 1000, "the coverage check sampled many visible points");

    // The cap keeps the most important lights (lowest indices) and counts what it dropped.
    std::vector<renderer::LocalLight> crowd(100);
    for (auto &light : crowd) {
        light.position = {0, 0, -10};
        light.radius = 1;
        light.intensity = 5;
    }
    renderer::assignLightsToClusters(crowd, view, grid);
    const auto crowded = renderer::clusterIndexForPoint(view, {0, 0, -10});
    require(crowded && grid.ranges[*crowded * 2 + 1] == renderer::maxLightsPerCluster &&
                grid.maxCount == renderer::maxLightsPerCluster && grid.overflow > 0,
            "a cluster is capped at 64 lights and the overflow is counted");
    for (std::uint32_t entry = 0; entry < renderer::maxLightsPerCluster; ++entry)
        require(grid.indices[grid.ranges[*crowded * 2] + entry] == entry,
                "the cap keeps the most important lights");

    // Culled: off-screen and behind-the-camera lights are not stored; a light around the camera is.
    std::vector<renderer::LocalLight> culled(3);
    culled[0].position = {1000, 0, -10};
    culled[1].position = {0, 0, 20};
    culled[2].position = {0, 0, -300};
    for (auto &light : culled)
        light.radius = 1;
    renderer::assignLightsToClusters(culled, view, grid);
    require(grid.assignments == 0 && grid.occupied == 0,
            "lights outside the frustum or beyond the far plane are culled");
    std::vector<renderer::LocalLight> around(1);
    around[0].position = {0, 0, 0};
    around[0].radius = 5;
    renderer::assignLightsToClusters(around, view, grid);
    const auto close = renderer::clusterIndexForPoint(view, {0, 0, -3});
    require(close && grid.ranges[*close * 2 + 1] == 1,
            "a light enclosing the camera reaches the clusters in front of it");
    require(renderer::maxVisibleLights == 256, "the clustered renderer shades up to 256 lights");
}

void localShadowBudget() {
    using renderer::LocalLight;
    const auto make = [](bool spot, bool shadows) {
        LocalLight light;
        light.spot = spot;
        light.castShadows = shadows;
        return light;
    };
    // Importance order: point, point, spot, plain, spot.
    const std::vector<LocalLight> ranked{make(false, true), make(false, true), make(true, true),
                                         make(true, false), make(true, true)};
    const auto roomy = renderer::allocateLocalShadows(ranked, 8, 24);
    require(roomy.baseLayer == std::vector<int>({0, 6, 12, -1, 13}) && roomy.shadowed == 4 &&
                roomy.layersUsed == 14 && roomy.candidates == 4 && roomy.fallbacks == 0,
            "a point takes six layers, a spot one, unshadowed lights none");
    const auto tight = renderer::allocateLocalShadows(ranked, 8, 7);
    require(tight.baseLayer == std::vector<int>({0, -1, 6, -1, -1}) && tight.shadowed == 2 &&
                tight.fallbacks == 2,
            "a light that does not fit falls back; the rest still may take what is left");
    const auto few = renderer::allocateLocalShadows(ranked, 2, 24);
    require(few.baseLayer == std::vector<int>({0, 6, -1, -1, -1}) && few.shadowed == 2 &&
                few.fallbacks == 2,
            "the light budget keeps only the most important shadow casters");
    const auto none = renderer::allocateLocalShadows(ranked, 0, 24);
    require(none.shadowed == 0 && none.layersUsed == 0 && none.fallbacks == 4,
            "a zero budget shadows nothing and reports every request as a fallback");

    // Cube faces: a point on a face axis lands in the middle of its map at the expected depth.
    LocalLight point;
    point.position = {1, 2, 3};
    point.radius = 10;
    for (unsigned face = 0; face < renderer::pointShadowFaces; ++face) {
        const auto basis = renderer::pointShadowFace(face);
        const auto matrix = renderer::pointShadowMatrix(point, face, 512);
        const core::Vec3 onAxis{point.position.x + basis.forward.x * 4,
                                point.position.y + basis.forward.y * 4,
                                point.position.z + basis.forward.z * 4};
        const auto projected = renderer::transformPoint(matrix, onAxis);
        require(near(projected.x, 0, 1e-3f) && near(projected.y, 0, 1e-3f) &&
                    near(projected.z,
                         renderer::shadowDepthForDistance(4, renderer::localShadowNear, 10), 1e-4f),
                "a point on a cube face axis projects to the face centre at its depth");
        const core::Vec3 edge{onAxis.x + basis.right.x * 3.9f, onAxis.y + basis.right.y * 3.9f,
                              onAxis.z + basis.right.z * 3.9f};
        const auto atEdge = renderer::transformPoint(matrix, edge);
        require(std::abs(atEdge.x) < 1 && std::abs(atEdge.x) > 0.9f,
                "the 90 degree cube face reaches almost to its border");
        require(renderer::pointShadowFaceFor({basis.forward.x * 4 + basis.right.x * 3.9f,
                                              basis.forward.y * 4 + basis.right.y * 3.9f,
                                              basis.forward.z * 4 + basis.right.z * 3.9f}) == face,
                "the dominant axis picks the cube face");
    }
    require(renderer::pointShadowFaceFor({-1, 0.5f, 0.2f}) == 1 &&
                renderer::pointShadowFaceFor({0.1f, 3, -1}) == 2 &&
                renderer::pointShadowFaceFor({0, -2, 1}) == 3 &&
                renderer::pointShadowFaceFor({0.3f, 0.2f, -5}) == 5,
            "face selection follows the largest component and its sign");
    require(renderer::pointShadowTanHalf(512) > 1 && renderer::pointShadowTanHalf(512) < 1.02f,
            "cube faces carry a small guard band");

    // Spot: one perspective map covering the outer cone with a margin.
    LocalLight spot;
    spot.position = {0, 5, 0};
    spot.direction = {0, -1, 0};
    spot.spot = true;
    spot.radius = 20;
    spot.cosOuter = std::cos(30 * 3.14159265f / 180);
    const auto matrix = renderer::spotShadowMatrix(spot);
    const auto axis = renderer::transformPoint(matrix, {0, 0, 0});
    require(
        near(axis.x, 0, 1e-3f) && near(axis.y, 0, 1e-3f) &&
            near(axis.z, renderer::shadowDepthForDistance(5, renderer::localShadowNear, 20), 1e-4f),
        "the spot axis projects to the map centre");
    const auto coneEdge =
        renderer::transformPoint(matrix, {5 * std::tan(30 * 3.14159265f / 180) * 0.999f, 0, 0});
    require(std::abs(coneEdge.x) < 1 && std::abs(coneEdge.x) > 0.9f,
            "the outer cone edge lies just inside the shadow map");
    const auto outside =
        renderer::transformPoint(matrix, {5 * std::tan(50 * 3.14159265f / 180), 0, 0});
    require(std::abs(outside.x) > 1, "directions outside the cone fall outside the map");
    // Caster culling: spheres in front of the spot map are kept, beside/behind/beyond are not.
    require(renderer::sphereInViewProjection(matrix, {0, 0, 0}, .5f) &&
                renderer::sphereInViewProjection(matrix, {0, 4, 0}, .1f) &&
                !renderer::sphereInViewProjection(matrix, {0, 9, 0}, .5f) &&
                !renderer::sphereInViewProjection(matrix, {0, -16, 0}, .5f) &&
                !renderer::sphereInViewProjection(matrix, {30, 0, 0}, 1) &&
                renderer::sphereInViewProjection(matrix, {30, 0, 0}, 40),
            "frustum culling keeps spheres inside the spot shadow map and drops the rest");
    for (unsigned face = 0; face < renderer::pointShadowFaces; ++face) {
        const auto basis = renderer::pointShadowFace(face);
        const auto faceMatrix = renderer::pointShadowMatrix(point, face, 512);
        const core::Vec3 ahead{point.position.x + basis.forward.x * 3,
                               point.position.y + basis.forward.y * 3,
                               point.position.z + basis.forward.z * 3};
        const core::Vec3 behind{point.position.x - basis.forward.x * 3,
                                point.position.y - basis.forward.y * 3,
                                point.position.z - basis.forward.z * 3};
        require(renderer::sphereInViewProjection(faceMatrix, ahead, .5f) &&
                    !renderer::sphereInViewProjection(faceMatrix, behind, .5f),
                "a cube face keeps the casters in its direction and drops the opposite ones");
    }
    require(renderer::shadowDepthForDistance(renderer::localShadowNear, renderer::localShadowNear,
                                             10) == 0 &&
                near(renderer::shadowDepthForDistance(10, renderer::localShadowNear, 10), 1) &&
                renderer::shadowDepthForDistance(2, 0.05f, 10) <
                    renderer::shadowDepthForDistance(3, 0.05f, 10),
            "shadow depth runs 0 at the near plane to 1 at the radius, increasing");
}

scene::Entity directionalEntity(std::uint64_t id, const char *name, float intensity) {
    scene::Entity entity;
    entity.id = id;
    entity.name = name;
    entity.mesh = false;
    entity.light = scene::LightComponent{};
    entity.light->type = scene::LightType::Directional;
    entity.light->intensity = intensity;
    return entity;
}

void directionalLightsAndSky() {
    scene::WorldLighting world;
    // Three Directional lights, none marked: the first is the sun, the others light unshadowed.
    std::vector<scene::Entity> level{directionalEntity(1, "SunA", 2),
                                     directionalEntity(2, "SunB", 3),
                                     directionalEntity(3, "SunC", 4)};
    auto setup = scene::gatherLightingSetup(level);
    require(setup.sun == &level[0] && setup.extraCount == 2 &&
                setup.extraDirectional[0] == &level[1] && setup.extraDirectional[1] == &level[2] &&
                setup.directionalCount == 3 && setup.ignoredDirectional == 0,
            "the first directional light is the sun; the others are extras in entity order");
    auto messages = scene::lightingDiagnostics(setup);
    require(messages.size() == 1 &&
                messages[0] == "Multiple directional lights: SunA is the sun; others light "
                               "without shadows",
            "multiple directional lights name the sun and say the others are unshadowed");
    require(scene::lightWarning(level[0], setup).find("this light is the sun") !=
                    std::string::npos &&
                scene::lightWarning(level[1], setup)
                        .find("SunA is the sun; this light lights "
                              "without shadows") != std::string::npos,
            "each directional light's Details warning says its role");
    require(scene::effectiveWorldLighting(world, level).sunIntensity == 2,
            "the sun values come from the primary only");

    // Marking SunB as the Atmosphere Sun makes it primary.
    level[1].light->atmosphereSun = true;
    setup = scene::gatherLightingSetup(level);
    require(setup.sun == &level[1] && setup.extraCount == 2 &&
                setup.extraDirectional[0] == &level[0] && setup.extraDirectional[1] == &level[2],
            "the Atmosphere Sun mark selects the primary directional light");
    require(scene::effectiveWorldLighting(world, setup).sunIntensity == 3 &&
                scene::lightingDiagnostics(setup).size() == 1,
            "a single mark is not a further warning");
    level[2].light->atmosphereSun = true;
    setup = scene::gatherLightingSetup(level);
    messages = scene::lightingDiagnostics(setup);
    require(setup.sun == &level[1] && messages.size() == 2 &&
                messages[1].find("marked Atmosphere Sun") != std::string::npos,
            "two Atmosphere Sun marks are reported and the first wins");

    // Beyond four directional lights the rest are ignored loudly.
    std::vector<scene::Entity> crowd;
    for (std::uint64_t index = 0; index < 6; ++index)
        crowd.push_back(directionalEntity(index + 1, index < 4 ? "Used" : "Spare", 1));
    setup = scene::gatherLightingSetup(crowd);
    messages = scene::lightingDiagnostics(setup);
    require(setup.extraCount == 3 && setup.ignoredDirectional == 2 && setup.directionalCount == 6 &&
                setup.ignored.size() == 2 && messages.size() == 2 &&
                messages[1].find("only 4 are used") != std::string::npos &&
                messages[1].find("Spare, Spare") != std::string::npos &&
                scene::lightWarning(crowd[5], setup).find("ignored") != std::string::npos,
            "directional lights beyond the limit of four are named as ignored");

    // Disabled and invalid lights do not count.
    level[0].light->enabled = false;
    level[1].light->intensity = 99;
    level[2].light->atmosphereSun = false;
    setup = scene::gatherLightingSetup(level);
    require(setup.sun == &level[2] && setup.extraCount == 0 &&
                scene::lightingDiagnostics(setup).empty() &&
                scene::lightWarning(level[2], setup).empty(),
            "disabled or invalid directional lights are skipped without warnings");

    // Sky Light: replaces the hemispheric ambient; horizon/zenith stay World Settings.
    std::vector<scene::Entity> sky(2);
    sky[0].id = 1;
    sky[0].name = "Sky";
    sky[0].mesh = false;
    sky[0].light = editor::defaultLight(scene::LightType::Sky);
    require(scene::effectiveWorldLighting(world, std::span<const scene::Entity>{}) == world,
            "without a Sky Light the World Settings ambient is the fallback");
    auto lit = scene::effectiveWorldLighting(world, sky);
    const core::Vec3 gradient{(world.horizonColor.x + world.zenithColor.x) * .25f,
                              (world.horizonColor.y + world.zenithColor.y) * .25f,
                              (world.horizonColor.z + world.zenithColor.z) * .25f};
    require(near(lit.skyAmbient.x, gradient.x) && near(lit.skyAmbient.y, gradient.y) &&
                near(lit.skyAmbient.z, gradient.z) &&
                near(lit.groundAmbient.x, world.groundAmbient.x) &&
                lit.horizonColor.x == world.horizonColor.x &&
                lit.zenithColor.z == world.zenithColor.z && lit.sunIntensity == world.sunIntensity,
            "a captured-scene Sky Light derives ambient from the sky gradient and leaves the sun");
    sky[0].light->color = {1, .5f, 0.25f, 1};
    sky[0].light->intensity = 2;
    lit = scene::effectiveWorldLighting(world, sky);
    require(near(lit.skyAmbient.y, gradient.y * .5f * 2) &&
                near(lit.skyAmbient.z, gradient.z * .25f * 2),
            "the Sky Light colour tints the captured sky and intensity scales it");
    sky[0].light->skySource = scene::SkyLightSource::SpecifiedColor;
    sky[0].light->lowerColor = {.1f, .2f, .3f, 1};
    lit = scene::effectiveWorldLighting(world, sky);
    require(near(lit.skyAmbient.x, 2) && near(lit.skyAmbient.y, 1) && near(lit.skyAmbient.z, .5f) &&
                near(lit.groundAmbient.x, .2f) && near(lit.groundAmbient.y, .4f) &&
                near(lit.groundAmbient.z, .6f),
            "a specified-colour Sky Light uses its colours times intensity for both hemispheres");
    sky[0].light->intensity = 16;
    sky[0].light->color = {1, 1, 1, 1};
    lit = scene::effectiveWorldLighting(world, sky);
    require(lit.skyAmbient.x == 4, "sky ambient stays inside the World Settings colour range");
    scene::WorldSettings validated;
    validated.lighting = lit;
    scene::validateWorldSettings(validated);
    sky[0].light->enabled = false;
    require(scene::effectiveWorldLighting(world, sky) == world, "a disabled Sky Light is ignored");
    sky[0].light->enabled = true;
    sky[1] = sky[0];
    sky[1].id = 2;
    sky[1].name = "SkyB";
    setup = scene::gatherLightingSetup(sky);
    messages = scene::lightingDiagnostics(setup);
    require(setup.sky == &sky[0] && setup.skyCount == 2 && messages.size() == 1 &&
                messages[0] == "Multiple Sky Lights: Sky is used; others are ignored" &&
                scene::lightWarning(sky[1], setup).find("ignored") != std::string::npos &&
                scene::lightWarning(sky[0], setup).empty(),
            "multiple Sky Lights warn and the first is used");
}

void lightFormatsV17(const TemporaryRoot &root) {
    scene::Scene level;
    const auto skyId =
        level.create("Sky", {{0, 9, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0, noCollider());
    auto sky = editor::defaultLight(scene::LightType::Sky);
    sky.intensity = 2;
    sky.color = {.5f, .25f, .75f, 1};
    sky.skySource = scene::SkyLightSource::SpecifiedColor;
    sky.lowerColor = {.1f, .2f, .3f, 1};
    level.find(skyId)->light = sky;
    const auto sunId =
        level.create("Sun", {{0, 9, 1}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0, noCollider());
    auto sun = editor::defaultLight(scene::LightType::Directional);
    sun.atmosphereSun = true;
    level.find(sunId)->light = sun;
    const auto lampId =
        level.create("Lamp", {{0, 2, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0, noCollider());
    auto lamp = editor::defaultLight(scene::LightType::Point);
    lamp.shadowBias = .25f;
    lamp.shadowSlopeBias = .75f;
    level.find(lampId)->light = lamp;
    require(lamp.castShadows, "new Point lights cast shadows like Unreal's default");
    level.save(root.path / "v17.fps");
    const auto text = read(root.path / "v17.fps");
    require(text.rfind("fps-scene 22\n", 0) == 0 &&
                text.find("\nlight 1 3 1 0.5 0.25 0.75 2 ") != std::string::npos,
            "a Sky Light is stored as light type 3");
    const auto loaded = scene::Scene::load(root.path / "v17.fps");
    require(loaded.sameContent(level) && loaded.find(skyId)->light == sky &&
                loaded.find(sunId)->light->atmosphereSun &&
                loaded.find(lampId)->light->shadowBias == .25f &&
                loaded.find(lampId)->light->shadowSlopeBias == .75f &&
                loaded.find(lampId)->light->castShadows,
            "v17 light records round-trip the shadow bias, sun mark and sky fields");

    const std::string base =
        "fps-scene 17\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\nmesh 1 1 1 1 1 1 0\n"
        "collider 1 0 1 1 0 0.2 0 1 4294967295 0 0.05 0.05 1 0 0 0 0\nparent 0\nasset \"\"\n"
        "texture \"\"\ngameobject \"\"\nweapon-overrides 0\neditor 0\ndestructible 0\n"
        "explosive 0\nphysical-material \"\"\ncollider-overrides 0\n";
    const auto withLight = [&](const std::string &light) {
        return base + light + "\naudio 0\nend\n";
    };
    write(root.path / "bias.fps",
          withLight("light 1 1 1 1 1 1 10 5 0 20 30 1 2 0.5 0 0 0.1 0.1 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "bias.fps"); }, "shadow-bias");
    write(root.path / "slope.fps",
          withLight("light 1 1 1 1 1 1 10 5 0 20 30 1 0.5 -1 0 0 0.1 0.1 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "slope.fps"); }, "shadow-slope-bias");
    write(root.path / "source.fps",
          withLight("light 1 3 1 1 1 1 1 5 0 20 30 0 0.5 0.5 0 5 0.1 0.1 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "source.fps"); }, "malformed light");
    write(root.path / "lower.fps",
          withLight("light 1 3 1 1 1 1 1 5 0 20 30 0 0.5 0.5 0 0 2 0.1 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "lower.fps"); }, "lower-color");
    write(root.path / "short.fps", withLight("light 1 1 1 1 1 1 10 5 0 20 30 1 0.5 0.5"));
    rejects([&] { (void)scene::Scene::load(root.path / "short.fps"); }, "malformed light");

    // v16 migration: shadow bias neutral, no sun mark, captured sky, default lower colour.
    std::string v16 = withLight("light 1 1 1 1 1 1 10 5 0 20 30 1");
    v16.replace(0, std::string("fps-scene 17").size(), "fps-scene 16");
    write(root.path / "v16.fps", v16);
    const auto migrated = scene::Scene::load(root.path / "v16.fps");
    const auto &light = *migrated.entities().front().light;
    require(light.castShadows && light.shadowBias == .5f && light.shadowSlopeBias == .5f &&
                !light.atmosphereSun && light.skySource == scene::SkyLightSource::CapturedScene &&
                light.lowerColor == scene::LightComponent{}.lowerColor,
            "v16 light records migrate with the neutral v17 defaults");
    write(root.path / "v16-none.fps", [&] {
        std::string body = withLight("light 0");
        body.replace(0, std::string("fps-scene 17").size(), "fps-scene 16");
        return body;
    }());
    require(!scene::Scene::load(root.path / "v16-none.fps").entities().front().light,
            "v16 'light 0' records stay empty");
}

void blueprintFormatV5(const TemporaryRoot &root) {
    resources::ResourceManager resources(root.path);
    auto sky = editor::defaultLight(scene::LightType::Sky);
    sky.skySource = scene::SkyLightSource::SpecifiedColor;
    sky.color = {.25f, .5f, .75f, 1};
    sky.lowerColor = {.0625f, .125f, .25f, 1};
    sky.intensity = 1.5f;
    auto sun = editor::defaultLight(scene::LightType::Directional);
    sun.atmosphereSun = true;
    const scene::GameObjectBlueprint skyBlueprint{"Sky", {sky}};
    scene::saveGameObjectBlueprint(root.path / "sky.fpsobj", skyBlueprint);
    const auto text = read(root.path / "sky.fpsobj");
    require(text.rfind("fps-game-object 12\n", 0) == 0 &&
                text.find("type 3\n") != std::string::npos &&
                text.find("sky-source 1\n") != std::string::npos &&
                text.find("lower-color 0.0625 0.125 0.25 1\n") != std::string::npos &&
                text.find("shadow-bias 0.5\n") != std::string::npos &&
                text.find("atmosphere-sun 0\n") != std::string::npos,
            "v5 Blueprints write the sky light type and the new light fields");
    require(scene::loadGameObjectBlueprint(resources, "sky.fpsobj") == skyBlueprint,
            "a Sky Light Blueprint round-trips");
    const scene::GameObjectBlueprint sunBlueprint{"Sun", {sun}};
    scene::saveGameObjectBlueprint(root.path / "sun.fpsobj", sunBlueprint);
    require(scene::loadGameObjectBlueprint(resources, "sun.fpsobj") == sunBlueprint,
            "an Atmosphere Sun Blueprint round-trips");

    // v4 documents (before the new fields) load unchanged with defaults.
    write(
        root.path / "v4.fpsobj",
        "fps-game-object 4\nname \"Old\"\ncomponent light\ntype 2\ncast-shadows 1\nendcomponent\n");
    const auto old = scene::loadGameObjectBlueprint(resources, "v4.fpsobj");
    const auto &oldLight = std::get<scene::LightComponent>(old.components.front());
    require(oldLight.type == scene::LightType::Spot && oldLight.castShadows &&
                oldLight.shadowBias == .5f &&
                oldLight.skySource == scene::SkyLightSource::CapturedScene,
            "v4 Blueprints migrate to v5 with default shadow bias and sky fields");
    write(root.path / "bad-bias.fpsobj",
          "fps-game-object 5\nname \"Bad\"\ncomponent light\nshadow-bias 3\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "bad-bias.fpsobj"); },
            "light.shadow-bias");
    write(root.path / "bad-sky.fpsobj",
          "fps-game-object 5\nname \"Bad\"\ncomponent light\ntype 3\nintensity 40\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "bad-sky.fpsobj"); },
            "light.intensity");

    // Project settings carry the shadow budget; omitted fields keep the defaults.
    const auto defaults = scene::parseProjectSettings("fps-project-settings 1\n");
    require(defaults.maxShadowedLights == 8 && defaults.shadowResolution == 512 &&
                defaults.shadowLayers == 24,
            "the default shadow budget is 8 lights, 512 texels and 24 layers");
    const auto tuned = scene::parseProjectSettings("fps-project-settings 1\nmax-shadowed-lights "
                                                   "4\nshadow-resolution 1024\nshadow-layers 12\n");
    require(tuned.maxShadowedLights == 4 && tuned.shadowResolution == 1024 &&
                tuned.shadowLayers == 12 &&
                scene::parseProjectSettings(scene::serializeProjectSettings(tuned)) == tuned,
            "the shadow budget parses and round-trips");
    rejects(
        [] {
            (void)scene::parseProjectSettings("fps-project-settings 1\nshadow-resolution 100\n");
        },
        "shadow-resolution");
}

void iconOcclusion() {
    core::Camera camera;
    camera.position = {0, 1, 10};
    camera.pitch = 0;
    camera.yaw = 0;
    const editor::Viewport viewport{0, 0, 800, 600};
    std::vector<scene::Entity> entities(6);
    entities[0].id = 1; // a wall across the view: box x -5..5, y -4..6, z -0.5..0.5
    entities[0].transform.position = {0, 1, 0};
    entities[0].transform.scale = {10, 10, 1};
    const auto lamp = [&](std::size_t slot, std::uint64_t id, core::Vec3 position) {
        entities[slot].id = id;
        entities[slot].mesh = false;
        entities[slot].light = scene::LightComponent{};
        entities[slot].transform.position = position;
    };
    lamp(1, 2, {2, 1, -5});     // behind the wall: occluded
    lamp(2, 3, {-2, 1, 5});     // in front of the wall
    lamp(3, 4, {8, 1, -3});     // past the wall edge: the sight line clears it
    lamp(4, 5, {0, 1, 0});      // inside the wall's volume (a light in its own fixture)
    lamp(5, 6, {-3, 1, 0.56f}); // resting just in front of the wall surface
    const auto icons = editor::layoutIcons(entities, camera, viewport);
    const auto find = [&](std::uint64_t id) {
        const auto found = std::find_if(icons.begin(), icons.end(),
                                        [&](const auto &icon) { return icon.id == id; });
        require(found != icons.end(), "the icon was laid out");
        return *found;
    };
    require(find(2).occluded, "an icon behind a wall is occluded");
    require(!find(3).occluded && !find(5).occluded && !find(6).occluded,
            "icons in front of, inside or resting on geometry stay visible");
    require(!find(4).occluded, "an icon past the wall's edge is not blocked by it");
    const auto hidden = find(2);
    require(!editor::pickIcon(icons, hidden.centre), "an occluded icon is not clickable");
    const auto visible = find(3);
    require(editor::pickIcon(icons, visible.centre) == 3u, "a visible icon is clickable");
    const auto ungated =
        editor::layoutIcons(entities, camera, viewport, editor::viewportIconHalfSize, false);
    const auto stillHidden =
        std::find_if(ungated.begin(), ungated.end(), [](const auto &icon) { return icon.id == 2; });
    require(stillHidden != ungated.end() && !stillHidden->occluded &&
                editor::pickIcon(ungated, stillHidden->centre) == 2u,
            "with the depth test off every icon is visible and clickable");

    // The helper itself: eye/target segments against the actor boxes.
    const core::Vec3 eye = camera.position;
    require(editor::iconOccluded(eye, {2, 1, -5}, entities, 2) &&
                !editor::iconOccluded(eye, {2, 1, -5}, entities, 1),
            "the wall actor itself never hides its own icon");
    require(!editor::iconOccluded(eye, {2, 1, 5}, entities, 0) &&
                !editor::iconOccluded({0, 1, 0}, {2, 1, -5}, entities, 0),
            "nothing occludes a target in front of the wall or an eye inside the wall");
    entities[0].tint[3] = .5f;
    require(!editor::iconOccluded(eye, {2, 1, -5}, entities, 2),
            "a translucent wall does not occlude");
    entities[0].tint[3] = 3;
    require(!editor::iconOccluded(eye, {2, 1, -5}, entities, 2),
            "an emissive effect mesh does not occlude");
    entities[0].tint[3] = 1;
    entities[0].mesh = false;
    require(!editor::iconOccluded(eye, {2, 1, -5}, entities, 2),
            "a mesh-less actor does not occlude");
    entities[0].mesh = true;
    entities[0].transform.rotation = {0, 3.14159265f / 2, 0}; // turned: now thin along X
    require(!editor::iconOccluded(eye, {2, 1, -5}, entities, 2) &&
                editor::iconOccluded(eye, {0.2f, 1, -8}, entities, 2),
            "occlusion follows the actor's rotated bounds");
}

void createdSkyLight() {
    scene::Scene level;
    const auto sky = editor::createLightActor(level, scene::LightType::Sky, {0, 5, 0});
    const auto entity = *level.find(sky); // a copy: creating more actors reallocates
    require(entity.name == "SkyLight" && entity.light->type == scene::LightType::Sky &&
                !entity.mesh && !scene::lightError(*entity.light) &&
                editor::iconKind(entity) == editor::ViewportIconKind::SkyLight,
            "Create > Light > Sky Light makes a mesh-less actor with its own icon");
    require(!(scene::effectiveWorldLighting({}, level.entities()) == scene::WorldLighting{}),
            "the created Sky Light replaces the World Settings ambient");
    const auto spot = editor::createLightActor(level, scene::LightType::Spot, {0, 2, 0});
    require(level.find(spot)->light->castShadows,
            "new spot lights cast shadows like Unreal's default");
    scene::Entity edited = entity;
    scene::Entity after = edited;
    after.light->lowerColor = {.3f, .2f, .1f, 1};
    after.light->skySource = scene::SkyLightSource::SpecifiedColor;
    auto other = *level.find(sky);
    editor::propagateEdit(edited, after, other);
    require(other.light->lowerColor == after.light->lowerColor &&
                other.light->skySource == scene::SkyLightSource::SpecifiedColor,
            "multi-edit propagates sky light fields");
}

// ADR 0053: the Directional Light's cascaded shadow map fields in scene v18 and .fpsobj v6.
void cascadeFields(const TemporaryRoot &root) {
    // Defaults and the shared ranges: scene validation and the renderer agree.
    const scene::LightComponent defaults;
    require(defaults.dynamicShadowDistance == 80 && defaults.numCascades == 3 &&
                defaults.cascadeDistributionExponent == 3 &&
                defaults.cascadeTransitionFraction == .1f && !scene::lightError(defaults),
            "a new light uses Unreal-like cascade defaults: 80 m, 3 cascades, exponent 3, 0.1");
    const renderer::CascadeSettings rendererDefaults;
    require(rendererDefaults.count == static_cast<unsigned>(defaults.numCascades) &&
                rendererDefaults.distance == defaults.dynamicShadowDistance &&
                rendererDefaults.exponent == defaults.cascadeDistributionExponent &&
                rendererDefaults.transitionFraction == defaults.cascadeTransitionFraction,
            "the renderer's cascade defaults match the light component's");
    const auto field = [&](auto edit) {
        auto light = defaults;
        edit(light);
        const char *error = scene::lightError(light);
        return std::string(error ? error : "");
    };
    require(field([](auto &l) { l.dynamicShadowDistance = .5f; }) == "dynamic-shadow-distance" &&
                field([](auto &l) { l.dynamicShadowDistance = 2001; }) ==
                    "dynamic-shadow-distance" &&
                field([](auto &l) { l.dynamicShadowDistance = 2000; }).empty() &&
                field([](auto &l) { l.dynamicShadowDistance = 1; }).empty() &&
                field([](auto &l) { l.numCascades = 0; }) == "num-cascades" &&
                field([](auto &l) { l.numCascades = 5; }) == "num-cascades" &&
                field([](auto &l) { l.numCascades = 4; }).empty() &&
                field([](auto &l) { l.cascadeDistributionExponent = .9f; }) ==
                    "cascade-distribution-exponent" &&
                field([](auto &l) { l.cascadeDistributionExponent = 4.1f; }) ==
                    "cascade-distribution-exponent" &&
                field([](auto &l) { l.cascadeTransitionFraction = -.1f; }) ==
                    "cascade-transition-fraction" &&
                field([](auto &l) { l.cascadeTransitionFraction = .51f; }) ==
                    "cascade-transition-fraction" &&
                field([](auto &l) { l.cascadeTransitionFraction = std::nanf(""); }) ==
                    "cascade-transition-fraction",
            "cascade fields are range checked and named");
    for (const auto &[count, distance, exponent, transition] :
         {std::tuple{1, 1.f, 1.f, 0.f}, std::tuple{4, 2000.f, 4.f, .5f}}) {
        scene::LightComponent edge;
        edge.numCascades = count;
        edge.dynamicShadowDistance = distance;
        edge.cascadeDistributionExponent = exponent;
        edge.cascadeTransitionFraction = transition;
        require(!scene::lightError(edge) &&
                    !renderer::cascadeSettingsError(
                        {static_cast<unsigned>(count), distance, exponent, transition}),
                "the scene and renderer accept the same cascade range boundaries");
    }

    // Scene v18 round trip and text.
    scene::Scene level;
    const auto sunId =
        level.create("Sun", {{0, 9, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0, noCollider());
    auto sun = scene::LightComponent{};
    sun.type = scene::LightType::Directional;
    sun.castShadows = true;
    sun.atmosphereSun = true;
    sun.dynamicShadowDistance = 150.5f;
    sun.numCascades = 4;
    sun.cascadeDistributionExponent = 2.5f;
    sun.cascadeTransitionFraction = .25f;
    level.find(sunId)->light = sun;
    level.save(root.path / "v18.fps");
    const auto text = read(root.path / "v18.fps");
    require(text.rfind("fps-scene 22\n", 0) == 0 &&
                text.find(" 150.5 4 2.5 0.25\n") != std::string::npos,
            "scene v18 stores the four cascade fields at the end of the light record");
    const auto loaded = scene::Scene::load(root.path / "v18.fps");
    require(loaded.sameContent(level) && loaded.find(sunId)->light == sun,
            "cascade fields round-trip through the scene file");

    // Out-of-range values and truncated records are rejected with the field name.
    const std::string base =
        "fps-scene 18\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\nmesh 1 1 1 1 1 1 0\n"
        "collider 1 0 1 1 0 0.2 0 1 4294967295 0 0.05 0.05 1 0 0 0 0\nparent 0\nasset \"\"\n"
        "texture \"\"\ngameobject \"\"\nweapon-overrides 0\neditor 0\ndestructible 0\n"
        "explosive 0\nphysical-material \"\"\ncollider-overrides 0\n";
    const auto withLight = [&](const std::string &tail) {
        return base + "light 1 0 1 1 1 1 8 5 0 20 35 1 0.5 0.5 1 0 0.07 0.065 0.055 " + tail +
               "\naudio 0\nend\n";
    };
    write(root.path / "ok18.fps", withLight("80 3 3 0.1"));
    require(scene::Scene::load(root.path / "ok18.fps").entities().front().light->atmosphereSun,
            "a hand-written v18 light record loads");
    write(root.path / "distance.fps", withLight("0.5 3 3 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "distance.fps"); },
            "dynamic-shadow-distance");
    write(root.path / "cascades.fps", withLight("80 9 3 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "cascades.fps"); }, "num-cascades");
    write(root.path / "exponent.fps", withLight("80 3 7 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "exponent.fps"); },
            "cascade-distribution-exponent");
    write(root.path / "transition.fps", withLight("80 3 3 0.9"));
    rejects([&] { (void)scene::Scene::load(root.path / "transition.fps"); },
            "cascade-transition-fraction");
    write(root.path / "short18.fps", withLight("80 3"));
    rejects([&] { (void)scene::Scene::load(root.path / "short18.fps"); }, "malformed light");
    write(root.path / "float-count.fps", withLight("80 2.5 3 0.1"));
    rejects([&] { (void)scene::Scene::load(root.path / "float-count.fps"); }, "malformed light");

    // v17 migration: the light record gains the default cascade settings; `light 0` stays empty.
    std::string v17 = base;
    v17.replace(0, std::string("fps-scene 18").size(), "fps-scene 17");
    write(root.path / "v17.fps",
          v17 + "light 1 0 1 1 1 1 8 5 0 20 35 1 0.5 0.5 1 0 0.07 0.065 0.055\naudio 0\nend\n");
    const auto migrated = scene::Scene::load(root.path / "v17.fps");
    const auto &light = *migrated.entities().front().light;
    require(light.type == scene::LightType::Directional && light.atmosphereSun &&
                light.dynamicShadowDistance == 80 && light.numCascades == 3 &&
                light.cascadeDistributionExponent == 3 && light.cascadeTransitionFraction == .1f,
            "v17 light records migrate with the default cascade settings");
    write(root.path / "v17-none.fps", v17 + "light 0\naudio 0\nend\n");
    require(!scene::Scene::load(root.path / "v17-none.fps").entities().front().light,
            "a v17 'light 0' record stays empty");
    // A v16 scene chains 16 -> 17 -> 18.
    std::string v16 = base;
    v16.replace(0, std::string("fps-scene 18").size(), "fps-scene 16");
    write(root.path / "v16c.fps", v16 + "light 1 0 1 1 1 1 8 5 0 20 35 1\naudio 0\nend\n");
    const auto chained = scene::Scene::load(root.path / "v16c.fps").entities().front().light;
    require(chained && chained->numCascades == 3 && chained->dynamicShadowDistance == 80,
            "older scenes migrate through every step");

    // .fpsobj v6.
    resources::ResourceManager resources(root.path);
    const scene::GameObjectBlueprint blueprint{"Sun", {sun}};
    scene::saveGameObjectBlueprint(root.path / "sun6.fpsobj", blueprint);
    const auto blueprintText = read(root.path / "sun6.fpsobj");
    require(blueprintText.rfind("fps-game-object 12\n", 0) == 0 &&
                blueprintText.find("dynamic-shadow-distance 150.5\n") != std::string::npos &&
                blueprintText.find("num-cascades 4\n") != std::string::npos &&
                blueprintText.find("cascade-distribution-exponent 2.5\n") != std::string::npos &&
                blueprintText.find("cascade-transition-fraction 0.25\n") != std::string::npos,
            ".fpsobj v6 writes the cascade fields");
    require(scene::loadGameObjectBlueprint(resources, "sun6.fpsobj") == blueprint,
            "cascade fields round-trip through a Blueprint");
    write(root.path / "v5.fpsobj",
          "fps-game-object 5\nname \"Old\"\ncomponent light\ntype 0\nintensity 3\n"
          "endcomponent\n");
    const auto old = scene::loadGameObjectBlueprint(resources, "v5.fpsobj");
    const auto &oldLight = std::get<scene::LightComponent>(old.components.front());
    require(oldLight.numCascades == 3 && oldLight.dynamicShadowDistance == 80 &&
                oldLight.intensity == 3,
            "v5 Blueprints load with the default cascade settings");
    write(root.path / "bad-cascades.fpsobj",
          "fps-game-object 6\nname \"Bad\"\ncomponent light\nnum-cascades 9\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "bad-cascades.fpsobj"); },
            "light.num-cascades");
    write(root.path / "bad-distance.fpsobj", "fps-game-object 6\nname \"Bad\"\ncomponent light\n"
                                             "dynamic-shadow-distance 99999\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "bad-distance.fpsobj"); },
            "light.dynamic-shadow-distance");
    write(root.path / "future.fpsobj", "fps-game-object 13\nname \"Future\"\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "future.fpsobj"); },
            "expected 1..12");

    // The primary sun's fields reach the renderer through scene-lights.
    scene::Entity entity;
    entity.id = 1;
    entity.light = sun;
    const std::array<scene::Entity, 1> entities{entity};
    const auto setup = scene::gatherLightingSetup(entities);
    require(setup.sun && setup.sun->light->numCascades == 4 &&
                setup.sun->light->dynamicShadowDistance == 150.5f,
            "the primary sun exposes its cascade settings");
}

} // namespace

// Orthographic clustering (ADR 0062): tiles span metres, not angles, so a light's footprint does
// not shrink with distance and index lookup matches the assignment.
void orthographicClusters() {
    renderer::ClusterView view;
    view.position = {0, 0, 40};
    view.orthographic = true;
    view.orthoHalfWidth = 8;
    view.orthoHalfHeight = 4.5f;
    view.nearPlane = 0.05f;
    view.farPlane = 100;
    renderer::LocalLight light;
    light.position = {4, 0, 5}; // 35 m in front of the camera, right half of the view
    light.radius = 1;
    light.intensity = 10;
    renderer::ClusterGrid grid;
    renderer::assignLightsToClusters(std::span<const renderer::LocalLight>(&light, 1), view, grid);
    require(grid.occupied > 0, "an orthographic light inside the box occupies clusters");
    const auto inside = renderer::clusterIndexForPoint(view, {4, 0, 5});
    require(inside && grid.ranges[*inside * 2 + 1] == 1,
            "the cluster under an orthographic light lists it");
    const auto left = renderer::clusterIndexForPoint(view, {-4, 0, 5});
    require(left && grid.ranges[*left * 2 + 1] == 0, "the mirrored cluster does not");
    require(!renderer::clusterIndexForPoint(view, {9, 0, 5}),
            "a point beyond the box width is outside the orthographic view");
    // The same light at twice the distance covers the same tiles (no perspective shrink).
    auto farLight = light;
    farLight.position.z = -30;
    renderer::ClusterGrid farGrid;
    renderer::assignLightsToClusters(std::span<const renderer::LocalLight>(&farLight, 1), view,
                                     farGrid);
    require(farGrid.boxes[0][1] == grid.boxes[0][1] && farGrid.boxes[0][2] == grid.boxes[0][2] &&
                farGrid.boxes[0][3] == grid.boxes[0][3] && farGrid.boxes[0][4] == grid.boxes[0][4],
            "an orthographic light covers the same screen tiles at any distance");
    // A light outside the box laterally is culled.
    auto outside = light;
    outside.position.x = 20;
    renderer::ClusterGrid outsideGrid;
    renderer::assignLightsToClusters(std::span<const renderer::LocalLight>(&outside, 1), view,
                                     outsideGrid);
    require(outsideGrid.occupied == 0, "a light beyond the orthographic box is culled");
}

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_light_tests <sandbox-assets>");
        orthographicClusters();
        TemporaryRoot root;
        sceneFormat(root);
        blueprintFormat(root);
        sunOverride();
        selectionAndFalloff();
        effectLights(argv[1]);
        iconPicking();
        editorActors(root);
        clusteredLights();
        localShadowBudget();
        directionalLightsAndSky();
        lightFormatsV17(root);
        blueprintFormatV5(root);
        cascadeFields(root);
        iconOcclusion();
        createdSkyLight();
        std::cout << "Light components, scene v18/.fpsobj v6/.fpsfx v2 formats, cascade fields, "
                     "sun override, "
                     "light selection, falloff, effect lights, icon picking and occlusion, "
                     "clustered lighting, local shadows, multiple directional lights and sky "
                     "light passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
