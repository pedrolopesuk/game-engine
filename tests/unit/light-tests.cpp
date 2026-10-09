// ADR 0050: light components (scene v16 + .fpsobj v4 + migrations), Sound Emitter records, sun
// override, per-frame light selection and falloff, transient effect lights (.fpsfx v2) and the
// editor's icon hit-testing.
#include "engine/renderer/lighting.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "engine/scene/scene-lights.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/effects.hpp"
#include "projects/fps-editor/multi-edit.hpp"
#include "projects/fps-editor/shape-actors.hpp"
#include "projects/fps-editor/viewport-icons.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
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
    require(text.rfind("fps-scene 16\n", 0) == 0, "scenes save as version 16");
    require(text.find("\nlight 1 2 1 1 0.5 0.25 42.5 9 0.200000003 15 30 0\naudio 0\nend\n") !=
                std::string::npos,
            "a spot light record must follow collider-overrides");
    require(text.find("\nlight 0\naudio 1 \"audio/hum.wav\" 0.5 1 2 20 0 1 3\nend\n") !=
                std::string::npos,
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
    require(migrated.entities().size() == 1 && !migrated.entities().front().light &&
                !migrated.entities().front().audio,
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
    require(text.rfind("fps-game-object 4\n", 0) == 0 &&
                text.find("component light\ntype 1\nenabled 1\ncolor 1 ") != std::string::npos,
            "v4 Blueprints write the light component");
    require(scene::loadGameObjectBlueprint(resources, "lamp.fpsobj") == lamp,
            "the light Blueprint round-trips");
    write(root.path / "old.fpsobj",
          "fps-game-object 3\nname \"Old\"\ncomponent light\nintensity 2\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "old.fpsobj"); },
            "requires fps-game-object version 4");
    write(root.path / "v3.fpsobj", "fps-game-object 3\nname \"Plain\"\ncomponent explosive\n"
                                   "radius 2\nendcomponent\n");
    require(scene::loadGameObjectBlueprint(resources, "v3.fpsobj").components.size() == 1,
            "v3 Blueprints migrate to v4 unchanged");
    write(root.path / "two.fpsobj", "fps-game-object 4\nname \"Two\"\ncomponent light\n"
                                    "endcomponent\ncomponent light\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "two.fpsobj"); },
            "component.light");
    write(root.path / "hot.fpsobj", "fps-game-object 4\nname \"Hot\"\ncomponent light\ntype 0\n"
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
    for (int index = 0; index < 100; ++index) {
        LocalLight light;
        light.position = {static_cast<float>(index), 0, -5};
        light.intensity = 10;
        light.radius = 4;
        lights.push_back(light);
    }
    const auto selected = renderer::selectLights(lights, {0, 0, 0}, {0, 0, -1});
    require(selected.size() == renderer::maxVisibleLights, "selection is capped at 64 lights");
    require(selected.front().position.x == 0 && selected[1].position.x == 1,
            "nearest lights are the most important");
    require(std::none_of(selected.begin(), selected.end(),
                         [](const LocalLight &light) { return light.position.x >= 64; }),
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
    gameplay::EffectSystem effects(content);
    gameplay::EffectSpawn request;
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
    std::vector<scene::Entity> entities(5);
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
    require(!editor::iconKind(entities[0]) &&
                editor::iconKind(entities[1]) == editor::ViewportIconKind::PointLight &&
                editor::iconKind(entities[2]) == editor::ViewportIconKind::AudioEmitter &&
                editor::iconKind(entities[3]) == editor::ViewportIconKind::Actor &&
                editor::iconKind(entities[4]) == editor::ViewportIconKind::SpotLight,
            "icon kinds follow light type, emitter and mesh-less actors");
    const auto icons = editor::layoutIcons(entities, camera, viewport);
    require(icons.size() == 3, "icons skip meshes and actors behind the camera");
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
    for (const auto id : {sun, point, spot, speaker}) {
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

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_light_tests <sandbox-assets>");
        TemporaryRoot root;
        sceneFormat(root);
        blueprintFormat(root);
        sunOverride();
        selectionAndFalloff();
        effectLights(argv[1]);
        iconPicking();
        editorActors(root);
        std::cout << "Light components, scene v16/.fpsobj v4/.fpsfx v2 formats, sun override, "
                     "light selection, falloff, effect lights and icon picking passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
