#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/property-reflection.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/destruction.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace {

using namespace fps;
using scene::DestructibleMaterial;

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
        throw std::runtime_error(std::string("wrong rejection diagnostic: ") + error.what());
    }
    throw std::runtime_error(std::string("invalid data was accepted: ") + fragment);
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-destruction-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        if (!std::filesystem::create_directory(path))
            throw std::runtime_error("could not create destruction fixture root");
    }
    ~TemporaryRoot() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

std::string read(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << text;
}

scene::Entity box(std::uint64_t id, core::Vec3 position, core::Vec3 scale,
                  scene::ColliderMotion motion = scene::ColliderMotion::Static) {
    scene::Entity entity;
    entity.id = id;
    entity.name = "box" + std::to_string(id);
    entity.transform = {position, scale, {}};
    entity.collider.motion = motion;
    return entity;
}

scene::Entity floorEntity() {
    return box(1, {0, -.5f, 0}, {80, 1, 80});
}

scene::Entity destructible(std::uint64_t id, core::Vec3 position, core::Vec3 scale,
                           DestructibleMaterial material) {
    auto entity = box(id, position, scale);
    entity.destructible = scene::destructiblePreset(material);
    return entity;
}

void stepBoth(physics::World &world, gameplay::Destruction &destruction, int ticks) {
    for (int tick = 0; tick < ticks; ++tick) {
        world.step({}, false);
        destruction.step(world, 1.f / 60.f);
    }
}

void presetDefaults() {
    const auto glass = scene::destructiblePreset(DestructibleMaterial::Glass);
    const auto wood = scene::destructiblePreset(DestructibleMaterial::Wood);
    const auto concrete = scene::destructiblePreset(DestructibleMaterial::Concrete);
    const auto metal = scene::destructiblePreset(DestructibleMaterial::Metal);
    require(wood == scene::DestructibleComponent{}, "Wood is the default-constructed preset");
    require(glass.health < wood.health && wood.health < concrete.health &&
                concrete.health < metal.health,
            "health ranks glass < wood < concrete < metal");
    require(glass.fragmentCount > wood.fragmentCount && wood.fragmentCount > concrete.fragmentCount,
            "glass breaks into the most, concrete into the fewest pieces");
    require(glass.spread > wood.spread && glass.debrisLifetime < wood.debrisLifetime,
            "glass sprays widest and clears fastest");
    require(wood.splinter > .5f && concrete.splinter == 0, "wood splinters, concrete is chunky");
    require(glass.impulseThreshold < wood.impulseThreshold &&
                wood.impulseThreshold < concrete.impulseThreshold,
            "impact strength needed to break rises with toughness");
    require(!metal.fractures && glass.fractures && wood.fractures && concrete.fractures,
            "only metal refuses to fracture");
    for (const auto material :
         {DestructibleMaterial::Glass, DestructibleMaterial::Wood, DestructibleMaterial::Concrete,
          DestructibleMaterial::Metal, DestructibleMaterial::Custom}) {
        const auto preset = scene::destructiblePreset(material);
        require(preset.material == material && !scene::destructibleError(preset),
                "every preset is valid and tagged with its material");
    }
    auto invalid = wood;
    invalid.fragmentCount = 1;
    require(std::string(scene::destructibleError(invalid)) == "fragments", "fragment floor");
    invalid = wood;
    invalid.health = std::nanf("");
    require(std::string(scene::destructibleError(invalid)) == "health", "NaN health rejected");
    invalid = wood;
    invalid.spread = 1.5f;
    require(std::string(scene::destructibleError(invalid)) == "spread", "spread ceiling");
}

void fragmentGeneration() {
    const core::Vec3 size{1.2f, .5f, .4f};
    for (const int count : {2, 7, 24, 64}) {
        const auto pieces = gameplay::fractureBox(size, count, .5f, 1234);
        require(static_cast<int>(pieces.size()) == count, "fracture yields exactly count pieces");
        double volume = 0;
        for (const auto &piece : pieces) {
            volume += static_cast<double>(piece.size.x) * piece.size.y * piece.size.z;
            for (const auto axis : {0, 1, 2}) {
                const float c = axis == 0   ? piece.center.x
                                : axis == 1 ? piece.center.y
                                            : piece.center.z;
                const float s = axis == 0 ? piece.size.x : axis == 1 ? piece.size.y : piece.size.z;
                const float half = (axis == 0 ? size.x : axis == 1 ? size.y : size.z) * .5f;
                require(s > 0 && c - s * .5f >= -half - 1e-4f && c + s * .5f <= half + 1e-4f,
                        "every piece stays inside the source bounds");
            }
        }
        require(std::abs(volume - size.x * size.y * size.z) < 1e-4,
                "pieces fill exactly the source volume");
        for (std::size_t a = 0; a < pieces.size(); ++a)
            for (std::size_t b = a + 1; b < pieces.size(); ++b) {
                const auto overlap = [&](float ca, float sa, float cb, float sb) {
                    return std::max(0.f, std::min(ca + sa * .5f, cb + sb * .5f) -
                                             std::max(ca - sa * .5f, cb - sb * .5f));
                };
                const float shared = overlap(pieces[a].center.x, pieces[a].size.x,
                                             pieces[b].center.x, pieces[b].size.x) *
                                     overlap(pieces[a].center.y, pieces[a].size.y,
                                             pieces[b].center.y, pieces[b].size.y) *
                                     overlap(pieces[a].center.z, pieces[a].size.z,
                                             pieces[b].center.z, pieces[b].size.z);
                require(shared < 1e-6f, "pieces never overlap");
            }
    }
    const auto first = gameplay::fractureBox(size, 16, .3f, 99);
    const auto again = gameplay::fractureBox(size, 16, .3f, 99);
    const auto other = gameplay::fractureBox(size, 16, .3f, 100);
    bool same = true, differs = false;
    for (std::size_t i = 0; i < first.size(); ++i) {
        same = same && first[i].center.x == again[i].center.x &&
               first[i].size.y == again[i].size.y && first[i].size.z == again[i].size.z;
        differs = differs || first[i].size.x != other[i].size.x ||
                  first[i].size.y != other[i].size.y || first[i].size.z != other[i].size.z;
    }
    require(same, "fracture is deterministic per seed");
    require(differs, "a different seed changes the pattern");
    // Splinters run along the grain (longest axis): their length-to-thickness ratio is larger.
    const auto ratio = [](const std::vector<gameplay::FragmentBox> &pieces) {
        double sum = 0;
        for (const auto &piece : pieces)
            sum += piece.size.x / std::max(piece.size.y, piece.size.z);
        return sum / static_cast<double>(pieces.size());
    };
    const core::Vec3 plank{2, .5f, .5f};
    require(ratio(gameplay::fractureBox(plank, 10, 1, 7)) >
                2 * ratio(gameplay::fractureBox(plank, 10, 0, 7)),
            "splinter 1 yields long planks along the grain");
    // A thin pane is not sliced into wafers through its thickness.
    for (const auto &shard : gameplay::fractureBox({1.5f, 1.2f, .02f}, 24, .2f, 5))
        require(std::abs(shard.size.z - .02f) < 1e-6f, "glass shards keep the pane thickness");
    rejects([] { (void)gameplay::fractureBox({0, 1, 1}, 4, 0, 1); }, "positive");
}

void damageBreaksIntoFragments() {
    auto crate = destructible(2, {0, .5f, 0}, {1, 1, 1}, DestructibleMaterial::Wood);
    crate.tint = {.8f, .6f, .4f, 1};
    crate.textureAsset = "materials/crate.png";
    const std::vector<scene::Entity> entities{floorEntity(), crate};
    physics::World world(entities);
    gameplay::Destruction destruction(entities);
    destruction.attach(world);
    const auto baseBodies = world.bodyCount();
    require(destruction.health(2) == 120 && destruction.health(1) < 0,
            "only destructible entities are tracked");
    require(destruction.applyDamage(2, 100, {0, .5f, .5f}, {0, 0, -1}), "damage lands");
    stepBoth(world, destruction, 1);
    require(destruction.broken().empty() && world.bodyPosition(2), "surviving crate stays whole");
    gameplay::CombatEvents events;
    gameplay::CombatEvents::Shot shot;
    shot.hit = true;
    shot.entity = 2;
    shot.end = {0, .5f, .5f};
    shot.direction = {0, 0, -1};
    events.shotEnds = {shot, shot};
    events.shotEnds[1].entity = 1; // the floor is not destructible
    require(destruction.applyShots(events, 25) == 1, "only the destructible hit takes damage");
    stepBoth(world, destruction, 1);
    require(destruction.broken() == std::vector<std::uint64_t>{2}, "crate breaks at zero health");
    require(!world.bodyPosition(2), "the source body leaves the physics world");
    require(destruction.liveFragments() == 10 && world.bodyCount() == baseBodies - 1 + 10,
            "the wood preset replaces the crate with ten fragment bodies");
    require(!destruction.applyDamage(2, 50, {}, {}), "a broken object takes no more damage");
    const auto breaks = destruction.takeBreaks();
    require(breaks.size() == 1 && breaks[0].fractured && breaks[0].fragments == 10 &&
                breaks[0].material == DestructibleMaterial::Wood,
            "one wood break event is reported");
    const auto sounds = destruction.takeSounds();
    require(sounds.size() == 1 && sounds[0].cue == gameplay::SoundCue::WoodBreak,
            "wood plays the wood break cue");
    require(destruction.takeSounds().empty() && destruction.takeBreaks().empty(),
            "events are consumed once");
    const auto &render = destruction.entities(world);
    require(render.size() == destruction.liveFragments() + destruction.activeParticles() &&
                destruction.activeParticles() > 0,
            "render list holds every fragment plus the splinter burst");
    for (std::size_t i = 0; i < destruction.liveFragments(); ++i) {
        const auto &piece = render[i];
        require(piece.textureAsset == crate.textureAsset && piece.tint == crate.tint &&
                    piece.id >= gameplay::destructionFragmentBaseId &&
                    piece.collider.shape == scene::ColliderShape::None,
                "fragments inherit texture/tint and render without a second collider");
    }
    // Fragments fly outward along the shot and settle on the floor.
    const auto ids = destruction.fragmentIds();
    std::vector<core::Vec3> start;
    for (const auto id : ids)
        start.push_back(*world.bodyPosition(id));
    stepBoth(world, destruction, 90);
    float moved = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto now = world.bodyPosition(ids[i]);
        require(now && now->y > -.2f, "fragments rest on the floor instead of falling through");
        moved += std::abs(now->x - start[i].x) + std::abs(now->z - start[i].z);
    }
    require(moved / static_cast<float>(ids.size()) > .1f, "fragments are launched outward");
}

void impulseBreaks() {
    // A heavy block dropped from 3 m: glass shatters, concrete shrugs it off.
    auto glass = destructible(2, {0, .1f, 0}, {1.4f, .2f, 1.4f}, DestructibleMaterial::Glass);
    auto concrete = destructible(3, {5, .1f, 0}, {1.4f, .2f, 1.4f}, DestructibleMaterial::Concrete);
    auto weightA = box(4, {0, 3, 0}, {.4f, .4f, .4f}, scene::ColliderMotion::Dynamic);
    auto weightB = box(5, {5, 3, 0}, {.4f, .4f, .4f}, scene::ColliderMotion::Dynamic);
    weightA.collider.massKg = weightB.collider.massKg = 20;
    const std::vector<scene::Entity> entities{floorEntity(), glass, concrete, weightA, weightB};
    physics::World world(entities);
    gameplay::Destruction destruction(entities);
    destruction.attach(world);
    stepBoth(world, destruction, 120);
    require(destruction.broken() == std::vector<std::uint64_t>{2},
            "the drop breaks glass by impact impulse but not concrete");
    require(destruction.health(3) ==
                scene::destructiblePreset(DestructibleMaterial::Concrete).health,
            "impacts below the threshold deal no damage");
    require(destruction.liveFragments() == 24, "glass shatters into its preset shard count");

    // Settling contacts during the grace period never break anything.
    auto resting = destructible(2, {0, .1f, 0}, {1, .2f, 1}, DestructibleMaterial::Glass);
    auto onTop = box(3, {0, .45f, 0}, {.4f, .4f, .4f}, scene::ColliderMotion::Dynamic);
    onTop.collider.massKg = 20;
    const std::vector<scene::Entity> settling{floorEntity(), resting, onTop};
    physics::World calm(settling);
    gameplay::Destruction calmDestruction(settling);
    calmDestruction.attach(calm);
    stepBoth(calm, calmDestruction, 120);
    require(calmDestruction.broken().empty(), "props settling at play start do not break glass");
}

void debrisCapAndExpiry() {
    std::vector<scene::Entity> entities{floorEntity()};
    for (std::uint64_t i = 0; i < 14; ++i)
        entities.push_back(destructible(10 + i, {static_cast<float>(i) * 2 - 14, 1, -3},
                                        {1.2f, 1, .05f}, DestructibleMaterial::Glass));
    physics::World world(entities);
    gameplay::Destruction destruction(entities);
    destruction.attach(world);
    const auto baseBodies = world.bodyCount();
    for (std::uint64_t i = 0; i < 14; ++i) {
        require(destruction.applyDamage(10 + i, 100, {}, {}), "glass takes the hit");
        stepBoth(world, destruction, 1);
        require(destruction.liveFragments() <= gameplay::Destruction::maxFragments,
                "live fragments never exceed the pool cap");
    }
    require(destruction.broken().size() == 14, "every pane broke");
    require(destruction.liveFragments() == gameplay::Destruction::maxFragments,
            "14 x 24 shards saturate the 256 fragment pool");
    require(world.bodyCount() == baseBodies - 14 + gameplay::Destruction::maxFragments,
            "evicted fragments also leave the physics world");
    const auto ids = destruction.fragmentIds();
    require(ids.front() == gameplay::destructionFragmentBaseId + 14 * 24 - 256,
            "the oldest fragments are evicted first");
    // Glass debris lives 4 s (+-15%) and shrinks during its final second.
    const auto volumes = [&] {
        std::unordered_map<std::uint64_t, float> result;
        const auto &render = destruction.entities(world);
        for (std::size_t i = 0; i < destruction.liveFragments(); ++i) {
            const auto s = render[i].transform.scale;
            result[render[i].id] = s.x * s.y * s.z;
        }
        return result;
    };
    stepBoth(world, destruction, 60);
    const auto early = volumes();
    require(early.size() == gameplay::Destruction::maxFragments, "no fragment expires early");
    stepBoth(world, destruction, 60 * 3 - 6);
    int shrinking = 0;
    for (const auto &[id, volume] : volumes())
        if (early.contains(id) && volume < early.at(id) * .9f)
            ++shrinking;
    require(shrinking > 0, "fragments fade by shrinking near the end of their life");
    stepBoth(world, destruction, 60 * 2);
    require(destruction.liveFragments() == 0, "every fragment expires after its lifetime");
    require(world.bodyCount() == baseBodies - 14, "expired fragment bodies are destroyed");
    require(destruction.activeParticles() == 0, "burst particles expire too");
    require(destruction.entities(world).empty(), "nothing is left to render");
}

void debrisCollisionOff() {
    auto pane = destructible(2, {0, 1, 0}, {1, 1, .1f}, DestructibleMaterial::Glass);
    pane.destructible->debrisCollision = false;
    pane.destructible->breakImpulse = 0;
    pane.destructible->spread = 0;
    const std::vector<scene::Entity> entities{floorEntity(), pane};
    physics::World world(entities);
    gameplay::Destruction destruction(entities);
    destruction.attach(world);
    (void)destruction.applyDamage(2, 100, {}, {});
    stepBoth(world, destruction, 1);
    require(destruction.liveFragments() == 24, "pane shattered");
    require(!world.raycast({0, 1, 2}, {0, 0, -1}, 4), "non-colliding debris ignores hitscan");
    stepBoth(world, destruction, 90);
    for (const auto id : destruction.fragmentIds())
        require(world.bodyPosition(id)->y > -.2f, "non-colliding debris still lands on the floor");
}

void metalDentsAndRadialDamage() {
    auto barrel = destructible(2, {0, .5f, 0}, {.6f, 1, .6f}, DestructibleMaterial::Metal);
    auto crate = destructible(3, {3, .5f, 0}, {1, 1, 1}, DestructibleMaterial::Wood);
    auto far = destructible(4, {30, .5f, 0}, {1, 1, 1}, DestructibleMaterial::Wood);
    const std::vector<scene::Entity> entities{floorEntity(), barrel, crate, far};
    physics::World world(entities);
    gameplay::Destruction destruction(entities);
    destruction.attach(world);
    require(destruction.applyDamage(2, 6000, {0, .5f, .3f}, {0, 0, -1}), "metal is hit");
    stepBoth(world, destruction, 1);
    require(destruction.broken().empty() && world.bodyPosition(2), "metal never fractures");
    const auto dents = destruction.takeBreaks();
    require(dents.size() == 1 && !dents[0].fractured && destruction.activeParticles() > 0,
            "metal reports a dent with a spark shower");
    require(destruction.takeSounds()[0].cue == gameplay::SoundCue::ImpactMetal, "metal clangs");
    require(destruction.health(2) == 5000, "a dent restores the metal's health");
    require(destruction.applyRadialDamage({3, .5f, 0}, 5, 500) == 2,
            "radial damage reaches destructibles inside the radius only");
    stepBoth(world, destruction, 1);
    require(destruction.broken() == std::vector<std::uint64_t>{3},
            "an explosion breaks the nearby crate");
    require(destruction.health(4) == 120, "objects outside the radius are untouched");
}

void sceneRoundTripAndMigration() {
    TemporaryRoot root;
    scene::Scene document;
    const auto plain = document.create("Plain", {}, true, {1, 1, 1, 1}, 1, 0);
    const auto glass =
        document.create("Window", {{0, 1, 0}, {1, 1, .05f}}, true, {1, 1, 1, 1}, 1, 0);
    auto settings = scene::destructiblePreset(DestructibleMaterial::Glass);
    settings.material = DestructibleMaterial::Custom;
    settings.massScale = .25f;
    settings.debrisCollision = false;
    settings.spread = .33f;
    document.find(glass)->destructible = settings;
    const auto path = root.path / "level.fps";
    document.save(path);
    const auto text = read(path);
    require(text.rfind("fps-scene 13\n", 0) == 0, "scenes save as version 13");
    require(text.find("destructible 0\n") != std::string::npos &&
                text.find("destructible 1 1 4 ") != std::string::npos,
            "each entity writes its destructible record");
    const auto loaded = scene::Scene::load(path);
    require(loaded.sameContent(document), "destructible settings round-trip");
    require(!loaded.find(plain)->destructible && loaded.find(glass)->destructible == settings,
            "loaded values match exactly");
    auto changed = loaded;
    changed.find(glass)->destructible->health = 21;
    require(!changed.sameContent(loaded), "sameContent compares destructible settings");

    // A version-12 file migrates to "no destructible override".
    write(root.path / "v12.fps", "fps-scene 12\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\n"
                                 "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0 0.2 0 0 1 4294967295 0 "
                                 "0.05 0.05 1 0 0 0 0\nparent 0\nasset \"\"\ntexture \"\"\n"
                                 "gameobject \"\"\nweapon-overrides 0\neditor 0\nend\n");
    const auto migrated = scene::Scene::load(root.path / "v12.fps");
    require(migrated.entities().size() == 1 && !migrated.entities()[0].destructible,
            "v12 entities migrate without a destructible override");
    const auto header = "fps-scene 13\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\n"
                        "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0 0.2 0 0 1 4294967295 0 0.05 "
                        "0.05 1 0 0 0 0\nparent 0\nasset \"\"\ntexture \"\"\ngameobject \"\"\n"
                        "weapon-overrides 0\neditor 0\n";
    write(root.path / "bad-range.fps",
          std::string(header) + "destructible 1 1 0 20 1 25 4 1 1 1 4 0.9 0.2 1\nend\n");
    rejects([&] { (void)scene::Scene::load(root.path / "bad-range.fps"); }, "fragments");
    write(root.path / "bad-material.fps",
          std::string(header) + "destructible 1 1 9 20 24 25 4 1 1 1 4 0.9 0.2 1\nend\n");
    rejects([&] { (void)scene::Scene::load(root.path / "bad-material.fps"); },
            "malformed destructible");
    write(root.path / "missing.fps", std::string(header) + "end\n");
    rejects([&] { (void)scene::Scene::load(root.path / "missing.fps"); }, "truncated");
}

void blueprintRoundTripAndMigration() {
    TemporaryRoot root;
    resources::ResourceManager resources(root.path);
    auto settings = scene::destructiblePreset(DestructibleMaterial::Concrete);
    settings.fragmentCount = 12;
    scene::ColliderComponent collider;
    const scene::GameObjectBlueprint blueprint{"Barrier", {collider, settings}};
    scene::saveGameObjectBlueprint(root.path / "barrier.fpsobj", blueprint);
    const auto text = read(root.path / "barrier.fpsobj");
    require(text.rfind("fps-game-object 2\n", 0) == 0,
            "a Blueprint with a destructible component saves as version 2");
    require(
        text.find("component destructible\nenabled 1\nmaterial 2\nhealth 600\nfragments 12\n") !=
            std::string::npos,
        "destructible fields are written through reflection");
    require(scene::loadGameObjectBlueprint(resources, "barrier.fpsobj") == blueprint,
            "the destructible component round-trips");
    const scene::GameObjectBlueprint plain{"Plain", {collider}};
    scene::saveGameObjectBlueprint(root.path / "plain.fpsobj", plain);
    require(read(root.path / "plain.fpsobj").rfind("fps-game-object 1\n", 0) == 0,
            "Blueprints without destruction keep the version-1 bytes");
    require(scene::loadGameObjectBlueprint(resources, "plain.fpsobj") == plain,
            "version-1 Blueprints migrate and load");
    auto legacy = text;
    legacy.replace(0, std::string("fps-game-object 2").size(), "fps-game-object 1");
    write(root.path / "legacy.fpsobj", legacy);
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "legacy.fpsobj"); },
            "requires fps-game-object version 2");
    auto future = text;
    future.replace(0, std::string("fps-game-object 2").size(), "fps-game-object 3");
    write(root.path / "future.fpsobj", future);
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "future.fpsobj"); },
            "unsupported version");
    auto invalid = blueprint;
    std::get<scene::DestructibleComponent>(invalid.components[1]).health = 0;
    require(!scene::validate(invalid).empty() &&
                scene::validate(invalid).front().code == "destructible.health",
            "validation names the out-of-range destructible field");
    require(scene::setProperty(invalid.components[1], "material", std::int64_t{0}) &&
                !scene::setProperty(invalid.components[1], "material", std::int64_t{7}) &&
                !scene::setProperty(invalid.components[1], "fragments", std::int64_t{65}),
            "reflection enforces the material enum and fragment range");

    // Instances inherit the Blueprint's settings unless the scene entity overrides them.
    scene::Entity instance;
    instance.id = 9;
    instance.name = "Instance";
    instance.gameObject = scene::GameObjectInstance{"barrier.fpsobj", {}};
    auto resolved = scene::resolveGameObjectInstance(resources, instance);
    require(resolved.entity.destructible == settings, "instances inherit destruction settings");
    auto disabled = settings;
    disabled.enabled = false;
    instance.destructible = disabled;
    resolved = scene::resolveGameObjectInstance(resources, instance);
    require(resolved.entity.destructible == disabled, "an instance override wins");
    gameplay::Destruction none(std::span<const scene::Entity>(&resolved.entity, 1));
    require(none.empty(), "a disabled override makes the instance indestructible");
}

void starterLevel(const std::filesystem::path &assets) {
    resources::ResourceManager resources(assets);
    const auto level = scene::Scene::load(assets.parent_path() / "scenes/starter_arena.fps");
    auto entities = level.worldEntities();
    for (auto &entity : entities)
        if (entity.gameObject)
            entity = scene::resolveGameObjectInstance(resources, entity).entity;
    std::set<DestructibleMaterial> materials;
    for (const auto &entity : entities) {
        const bool breakable = entity.destructible && entity.destructible->enabled;
        if (entity.name == "CenterCover" || entity.name == "CenterCoverRear" ||
            entity.name == "CenterCoverCrate" || entity.name == "StarterBot" ||
            entity.collider.target != 0)
            require(!breakable, "bot/nav cover and targets stay indestructible: " + entity.name);
        if (breakable)
            materials.insert(entity.destructible->material);
    }
    require(materials.contains(DestructibleMaterial::Wood) &&
                materials.contains(DestructibleMaterial::Glass) &&
                materials.contains(DestructibleMaterial::Concrete),
            "the starter arena has wood, glass and concrete destructibles");
    gameplay::Destruction destruction(entities);
    physics::World world(entities);
    destruction.attach(world);
    for (int tick = 0; tick < 180; ++tick) {
        world.step({}, false);
        destruction.step(world, 1.f / 60.f);
    }
    require(destruction.broken().empty(), "nothing in the starter arena breaks on its own");
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_destruction_tests <source-assets-root>");
        presetDefaults();
        fragmentGeneration();
        damageBreaksIntoFragments();
        impulseBreaks();
        debrisCapAndExpiry();
        debrisCollisionOff();
        metalDentsAndRadialDamage();
        sceneRoundTripAndMigration();
        blueprintRoundTripAndMigration();
        starterLevel(argv[1]);
        std::cout << "destruction verified\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "destruction test failed: " << error.what() << '\n';
        return 1;
    }
}
