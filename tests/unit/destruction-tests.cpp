#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/property-reflection.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/destruction.hpp"
#include "gameplay/fps/gameplay-content.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>

// Battlefield-style, data-driven destruction (ADR 0047/0048): presets and physical materials
// are assets; damage types, stages, local cell destruction, structural collapse, explosions and
// the debris budget are exercised against real Jolt bodies.

namespace {

using namespace fps;
using gameplay::DestructionEvent;
using gameplay::DestructionStage;
using scene::DamageType;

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

// --- Programmatic content (the same asset types the project ships) ----------------------------

constexpr const char *concretePath = "m/concrete.fpsphysmat";
constexpr const char *woodPath = "m/wood.fpsphysmat";
constexpr const char *metalPath = "m/metal.fpsphysmat";
constexpr const char *glassPath = "m/glass.fpsphysmat";
constexpr const char *immunePath = "m/immune.fpsphysmat";

scene::PhysicalMaterialAsset material(const char *name, float density,
                                      std::array<float, 5> multipliers) {
    scene::PhysicalMaterialAsset asset;
    asset.name = name;
    asset.density = density;
    asset.breakSound = "c/break.fpscue";
    asset.damageMultiplier = multipliers;
    return asset;
}

scene::DestructionPresetAsset fracturePreset(float health, int fragments, float impulse,
                                             float lifetime, float fade) {
    scene::DestructionPresetAsset preset;
    preset.name = "Fracture";
    preset.mode = scene::DestructionMode::Fracture;
    preset.health = health;
    preset.fragmentCount = fragments;
    preset.impulseThreshold = impulse;
    preset.debrisLifetime = lifetime;
    preset.debrisFade = fade;
    preset.damagedThreshold = .5f;
    preset.damagedTint = {.5f, .5f, .5f, 1};
    preset.damagedEffect = "fx/chips.fpsfx";
    preset.dustEffect = "fx/dust.fpsfx";
    return preset;
}

scene::DestructionPresetAsset cellPreset(int supportDistance, bool anchored) {
    scene::DestructionPresetAsset preset;
    preset.name = "Cells";
    preset.mode = scene::DestructionMode::Cells;
    preset.cellSize = .5f;
    preset.cellHealth = 50;
    preset.damageRadius = .3f;
    preset.anchored = anchored;
    preset.supportDistance = supportDistance;
    preset.collapseDelay = .2f;
    preset.cellFragments = 2;
    preset.dustEffect = "fx/dust.fpsfx";
    preset.damagedThreshold = .99f;
    preset.debrisCollision = false; // debris never blocks the hole probes below
    return preset;
}

std::shared_ptr<gameplay::GameplayContent> makeContent(int debrisBudget = 256) {
    scene::ProjectSettingsAsset settings;
    settings.defaultPhysicalMaterial = concretePath;
    settings.debrisBudget = debrisBudget;
    auto content = std::make_shared<gameplay::GameplayContent>(settings);
    content->addMaterial(concretePath, material("Concrete", 2400, {.05f, .4f, 3, .2f, 1}));
    content->addMaterial(woodPath, material("Wood", 450, {1, 2, 2.5f, 1, 1}));
    content->addMaterial(metalPath, material("Metal", 7800, {1, 1.5f, 1.5f, .5f, 1}));
    content->addMaterial(glassPath, material("Glass", 2500, {1, 1, 4, 1, 1}));
    content->addMaterial(immunePath, material("Immune", 1000, {0, 0, 0, 0, 0}));
    scene::EffectAsset burst;
    burst.name = "Burst";
    burst.emitters.emplace_back();
    content->addEffect("fx/dust.fpsfx", burst);
    content->addEffect("fx/chips.fpsfx", burst);
    content->addEffect("fx/boom.fpsfx", burst);
    content->addEffect("fx/dent.fpsfx", burst);
    scene::SoundCueAsset cue;
    cue.name = "Cue";
    cue.clips = {"a.wav"};
    content->addCue("c/break.fpscue", cue);
    content->addCue("c/boom.fpscue", cue);
    auto glass = fracturePreset(20, 24, 25, 4, 1);
    glass.spread = .9f;
    glass.splinter = .2f;
    glass.shape = scene::FragmentShape::Shards;
    glass.damagedThreshold = 0;
    content->addPreset("d/glass.fpsdestruct", glass);
    auto wood = fracturePreset(120, 10, 400, 10, 2);
    wood.shape = scene::FragmentShape::Planks;
    content->addPreset("d/wood.fpsdestruct", wood);
    content->addPreset("d/concrete.fpsdestruct", fracturePreset(600, 8, 20000, 15, 3));
    auto metal = fracturePreset(5000, 4, 0, 20, 3);
    metal.mode = scene::DestructionMode::Dent;
    metal.dentEffect = "fx/dent.fpsfx";
    metal.damagedThreshold = 0;
    content->addPreset("d/metal.fpsdestruct", metal);
    auto barrel = fracturePreset(40, 6, 0, 12, 2);
    barrel.damagedThreshold = 0;
    content->addPreset("d/barrel.fpsdestruct", barrel);
    auto persist = glass;
    persist.persistence = scene::DebrisPersistence::Persist;
    content->addPreset("d/persist.fpsdestruct", persist);
    auto despawn = glass;
    despawn.persistence = scene::DebrisPersistence::Despawn;
    content->addPreset("d/despawn.fpsdestruct", despawn);
    content->addPreset("d/wall.fpsdestruct", cellPreset(0, true));
    content->addPreset("d/wall-strength1.fpsdestruct", cellPreset(1, true));
    content->addPreset("d/wall-free.fpsdestruct", cellPreset(0, false));
    return content;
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
                           const char *preset, const char *materialPath) {
    auto entity = box(id, position, scale);
    entity.collider.physicalMaterial = materialPath;
    scene::DestructibleComponent settings;
    settings.preset = std::string("d/") + preset + ".fpsdestruct";
    entity.destructible = settings;
    return entity;
}

// Builds the world the way Player does: content assigns surfaces/densities first.
struct Rig {
    std::shared_ptr<gameplay::GameplayContent> content;
    std::vector<scene::Entity> entities;
    std::unique_ptr<physics::World> world;
    std::unique_ptr<gameplay::Destruction> destruction;
    Rig(std::vector<scene::Entity> source, std::shared_ptr<gameplay::GameplayContent> library)
        : content(std::move(library)), entities(std::move(source)) {
        content->prepare(entities);
        world = std::make_unique<physics::World>(entities);
        destruction = std::make_unique<gameplay::Destruction>(entities, content);
        destruction->attach(*world);
    }
    void step(int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            world->step({}, false);
            destruction->step(*world, 1.f / 60.f);
        }
    }
};

std::size_t count(const std::vector<DestructionEvent> &events, DestructionEvent::Kind kind) {
    return static_cast<std::size_t>(std::count_if(
        events.begin(), events.end(), [&](const auto &event) { return event.kind == kind; }));
}

// --- Tests -------------------------------------------------------------------------------------

void fragmentGeneration() {
    const core::Vec3 size{1.2f, .5f, .4f};
    for (const int pieceCount : {2, 7, 24, 64}) {
        const auto pieces = gameplay::fractureBox(size, pieceCount, .5f, 1234);
        require(static_cast<int>(pieces.size()) == pieceCount,
                "fracture yields exactly count pieces");
        double volume = 0;
        for (const auto &piece : pieces)
            volume += static_cast<double>(piece.size.x) * piece.size.y * piece.size.z;
        require(std::abs(volume - size.x * size.y * size.z) < 1e-4,
                "pieces fill exactly the source volume");
    }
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
    for (const auto &shard : gameplay::fractureBox({1.5f, 1.2f, .02f}, 24, .2f, 5))
        require(std::abs(shard.size.z - .02f) < 1e-6f, "glass shards keep the pane thickness");
    rejects([] { (void)gameplay::fractureBox({0, 1, 1}, 4, 0, 1); }, "positive");
}

void damageTypeMultipliers() {
    auto content = makeContent();
    Rig rig({floorEntity(), destructible(2, {0, .5f, 0}, {1, 1, 1}, "concrete", concretePath),
             destructible(3, {3, .5f, 0}, {1, 1, 1}, "wood", woodPath),
             destructible(4, {6, .5f, 0}, {1, 1, 1}, "wood", immunePath)},
            content);
    auto &d = *rig.destruction;
    require(d.applyDamage(2, 25, DamageType::Bullet, {}, {}) &&
                std::abs(d.health(2) - 598.75f) < 1e-3f,
            "concrete is nearly immune to small arms (x0.05)");
    require(d.applyDamage(2, 100, DamageType::HighCalibre, {}, {}) &&
                std::abs(d.health(2) - 558.75f) < 1e-3f,
            "high calibre rounds chip concrete (x0.4)");
    require(d.applyDamage(2, 100, DamageType::Explosive, {}, {}) &&
                std::abs(d.health(2) - 258.75f) < 1e-3f,
            "explosives tear concrete apart (x3)");
    require(d.applyDamage(3, 25, DamageType::Bullet, {}, {}) && d.health(3) == 95,
            "wood takes full bullet damage");
    require(d.applyDamage(3, 10, DamageType::HighCalibre, {}, {}) && d.health(3) == 75,
            "high calibre doubles against wood");
    require(!d.applyDamage(4, 1000, DamageType::Explosive, {}, {}) && d.health(4) == 120,
            "a material with a zero multiplier is immune");
    require(d.health(1) < 0, "non-destructibles are not tracked");
}

void stageTransitions() {
    auto content = makeContent();
    auto crate = destructible(2, {0, .5f, 0}, {1, 1, 1}, "wood", woodPath);
    crate.tint = {.8f, .6f, .4f, 1};
    crate.textureAsset = "materials/crate.png";
    Rig rig({floorEntity(), crate}, content);
    auto &d = *rig.destruction;
    require(d.applyDamage(2, 50, DamageType::Bullet, {0, .5f, .5f}, {0, 0, -1}) &&
                d.stage(2) == DestructionStage::Intact && d.hidden().empty(),
            "above the damaged threshold the object stays Intact");
    require(d.applyDamage(2, 20, DamageType::Bullet, {0, .5f, .5f}, {0, 0, -1}) &&
                d.stage(2) == DestructionStage::Damaged,
            "crossing 50% health enters the Damaged stage");
    const auto events = d.takeEvents();
    require(count(events, DestructionEvent::Kind::Damaged) == 1, "one Damaged event");
    const auto effects = d.takeEffects();
    require(effects.size() == 1 && effects[0].effect == content->effectHandle("fx/chips.fpsfx"),
            "the preset's damaged effect plays on the transition");
    require(d.hidden() == std::vector<std::uint64_t>{2}, "the authored render is replaced");
    const auto &render = d.entities(*rig.world);
    require(render.size() == 1 && render[0].id == 2 && std::abs(render[0].tint[0] - .4f) < 1e-5f &&
                std::abs(render[0].tint[1] - .3f) < 1e-5f &&
                render[0].textureAsset == crate.textureAsset,
            "the damaged copy is darkened by the preset tint");
    rig.step(1);
    require(rig.world->bodyPosition(2) && d.broken().empty(), "Damaged objects keep their body");
    gameplay::CombatEvents combat;
    gameplay::CombatEvents::Shot shot;
    shot.hit = true;
    shot.entity = 2;
    shot.end = {0, .5f, .5f};
    shot.direction = {0, 0, -1};
    combat.shotEnds = {shot, shot};
    combat.shotEnds[1].entity = 1; // the floor is not destructible
    require(d.applyShots(combat, 60, DamageType::Bullet) == 1,
            "only the destructible hit takes damage");
    rig.step(1);
    require(d.stage(2) == DestructionStage::Destroyed &&
                d.broken() == std::vector<std::uint64_t>{2},
            "zero health enters Destroyed");
    require(!rig.world->bodyPosition(2) && d.liveFragments() == 10,
            "the body is replaced by the preset's fragment count");
    const auto destroyed = d.takeEvents();
    require(count(destroyed, DestructionEvent::Kind::Destroyed) == 1 &&
                destroyed.back().fragments == 10,
            "one Destroyed event with its fragment count");
    const auto sounds = d.takeSounds();
    require(sounds.size() == 1 && sounds[0].cue == content->cueHandle("c/break.fpscue"),
            "the material's break cue plays");
    require(!d.applyDamage(2, 50, DamageType::Bullet, {}, {}), "destroyed objects take no damage");
    for (const auto &piece : d.entities(*rig.world))
        require(piece.textureAsset == crate.textureAsset &&
                    piece.id >= gameplay::destructionFragmentBaseId &&
                    piece.collider.shape == scene::ColliderShape::None,
                "fragments inherit texture and render without a second collider");
    // Fragments are launched outward and settle on the floor.
    const auto ids = d.fragmentIds();
    std::vector<core::Vec3> start;
    for (const auto id : ids)
        start.push_back(*rig.world->bodyPosition(id));
    rig.step(90);
    float moved = 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto now = rig.world->bodyPosition(ids[i]);
        require(now && now->y > -.2f, "fragments rest on the floor");
        moved += std::abs(now->x - start[i].x) + std::abs(now->z - start[i].z);
    }
    require(moved / static_cast<float>(ids.size()) > .1f, "fragments are launched outward");
}

void impulseBreaks() {
    auto content = makeContent();
    auto weightA = box(4, {0, 3, 0}, {.4f, .4f, .4f}, scene::ColliderMotion::Dynamic);
    auto weightB = box(5, {5, 3, 0}, {.4f, .4f, .4f}, scene::ColliderMotion::Dynamic);
    weightA.collider.massKg = weightB.collider.massKg = 20;
    Rig rig({floorEntity(), destructible(2, {0, .1f, 0}, {1.4f, .2f, 1.4f}, "glass", glassPath),
             destructible(3, {5, .1f, 0}, {1.4f, .2f, 1.4f}, "concrete", concretePath), weightA,
             weightB},
            content);
    rig.step(120);
    require(rig.destruction->broken() == std::vector<std::uint64_t>{2},
            "a drop breaks glass by impact impulse but not concrete");
    require(rig.destruction->health(3) == 600, "impacts below the threshold deal no damage");
    require(rig.destruction->liveFragments() == 24, "glass shatters into its preset shard count");
    auto onTop = box(3, {0, .45f, 0}, {.4f, .4f, .4f}, scene::ColliderMotion::Dynamic);
    onTop.collider.massKg = 20;
    Rig calm({floorEntity(), destructible(2, {0, .1f, 0}, {1, .2f, 1}, "glass", glassPath), onTop},
             content);
    calm.step(120);
    require(calm.destruction->broken().empty(), "props settling at play start break nothing");
}

void debrisBudgetAndPersistence() {
    std::vector<scene::Entity> entities{floorEntity()};
    for (std::uint64_t i = 0; i < 14; ++i)
        entities.push_back(destructible(10 + i, {static_cast<float>(i) * 2 - 14, 1, -3},
                                        {1.2f, 1, .05f}, "glass", glassPath));
    Rig rig(entities, makeContent(100));
    const auto baseBodies = rig.world->bodyCount();
    for (std::uint64_t i = 0; i < 14; ++i) {
        (void)rig.destruction->applyDamage(10 + i, 100, DamageType::Bullet, {}, {});
        rig.step(1);
        require(rig.destruction->liveFragments() <= 100,
                "live fragments never exceed the project debris budget");
    }
    require(rig.destruction->liveFragments() == 100 &&
                rig.world->bodyCount() == baseBodies - 14 + 100,
            "14 x 24 shards saturate the budget and evicted pieces leave the world");
    const auto ids = rig.destruction->fragmentIds();
    require(ids.front() == gameplay::destructionFragmentBaseId + 14 * 24 - 100,
            "the oldest fragments are evicted first");
    rig.step(60 * 6);
    require(rig.destruction->liveFragments() == 0, "fading debris expires after its lifetime");

    // Persist keeps debris (until the budget evicts it); Despawn pops without shrinking.
    auto content = makeContent();
    Rig persist({floorEntity(), destructible(2, {0, 1, 0}, {1, 1, .05f}, "persist", glassPath),
                 destructible(3, {4, 1, 0}, {1, 1, .05f}, "despawn", glassPath)},
                content);
    (void)persist.destruction->applyDamage(2, 100, DamageType::Bullet, {}, {});
    (void)persist.destruction->applyDamage(3, 100, DamageType::Bullet, {}, {});
    persist.step(1);
    require(persist.destruction->liveFragments() == 48, "both panes shattered");
    const auto volumes = [&] {
        double total = 0;
        for (const auto &piece : persist.destruction->entities(*persist.world))
            total += piece.transform.scale.x * piece.transform.scale.y * piece.transform.scale.z;
        return total;
    };
    const double before = volumes();
    persist.step(60 * 3);
    require(std::abs(volumes() - before) < 1e-6, "Persist and Despawn debris never shrink");
    persist.step(60 * 2);
    require(persist.destruction->liveFragments() == 24, "Despawn debris vanishes at its lifetime");
    persist.step(60 * 20);
    require(persist.destruction->liveFragments() == 24, "Persist debris stays");
}

void localCellDestruction() {
    auto content = makeContent();
    // A 3 x 2 m wooden wall: 6 x 4 cells of 0.5 m.
    Rig rig({floorEntity(), destructible(2, {0, 1, 0}, {3, 2, .3f}, "wall", woodPath)}, content);
    auto &d = *rig.destruction;
    require(d.cellCount(2) == 24 && d.cellGrid(2) == std::array<int, 3>{6, 4, 1},
            "the wall is split into a 6 x 4 cell grid");
    require(d.applyDamage(2, 60, DamageType::Bullet, {.25f, 1.25f, .15f}, {0, 0, -1}),
            "a hit damages the wall");
    require(d.cellAlive(2, 3, 2, 0) == false && d.aliveCells(2) == 23,
            "only the cell under the hit is removed (local destruction)");
    require(d.pendingCollapse(2) == 0, "a single hole leaves every cell supported");
    require(d.stage(2) == DestructionStage::Damaged, "the first hole enters the Damaged stage");
    rig.step(1);
    require(!rig.world->bodyPosition(2), "the monolithic body is replaced by cell bodies");
    require(!rig.world->raycast({.25f, 1.25f, 2}, {0, 0, -1}, 4),
            "a bullet passes through the hole");
    const auto blocked = rig.world->raycast({-.75f, 1.25f, 2}, {0, 0, -1}, 4);
    require(blocked && gameplay::isDestructionBody(blocked->entity),
            "intact parts of the wall still block shots through their cell bodies");
    require(d.liveFragments() == 2, "the removed cell breaks into its cell-fragment count");
    require(d.entities(*rig.world).size() == 5 + 2,
            "the wall renders as merged runs (5) plus the debris");
    // Shots routed through a cell body hit the owning wall.
    require(d.applyDamage(blocked->entity, 60, DamageType::Bullet, blocked->point, {0, 0, -1}) &&
                d.aliveCells(2) == 22,
            "damage on a cell body is routed to its wall");
}

void structuralCollapse() {
    auto content = makeContent();
    // 4 x 3 cells; knocking out the whole bottom row leaves every upper cell unsupported.
    Rig rig({floorEntity(), destructible(2, {0, .75f, 0}, {2, 1.5f, .3f}, "wall", woodPath)},
            content);
    auto &d = *rig.destruction;
    for (int x = 0; x < 4; ++x)
        (void)d.applyDamage(2, 100, DamageType::Bullet, {-.75f + x * .5f, .25f, .15f}, {0, 0, -1});
    require(d.aliveCells(2) == 8 && d.pendingCollapse(2) == 8,
            "connectivity flood fill marks every cell without a path to the ground");
    rig.step(1);
    require(d.aliveCells(2) == 8, "collapse waits for the preset delay");
    rig.step(15);
    require(d.aliveCells(2) == 0 && d.stage(2) == DestructionStage::Destroyed,
            "unsupported cells collapse and the wall is destroyed");
    const auto events = d.takeEvents();
    const auto collapsed = std::find_if(events.begin(), events.end(), [](const auto &event) {
        return event.kind == DestructionEvent::Kind::Collapsed;
    });
    require(collapsed != events.end() && collapsed->cells == 8, "one collapse of 8 cells");
    std::vector<float> heights;
    for (const auto id : d.fragmentIds())
        heights.push_back(rig.world->bodyPosition(id)->y);
    rig.step(30);
    float fell = 0;
    const auto ids = d.fragmentIds();
    for (std::size_t i = 0; i < ids.size(); ++i)
        fell += heights[i] - rig.world->bodyPosition(ids[i])->y;
    require(fell > .5f, "collapsed pieces fall under gravity");

    // Support strength: cells may hang at most N cells from an anchored column.
    Rig strong(
        {floorEntity(), destructible(2, {0, .5f, 0}, {3, 1, .3f}, "wall-strength1", woodPath)},
        content);
    for (int x = 1; x < 6; ++x)
        (void)strong.destruction->applyDamage(2, 100, DamageType::Bullet,
                                              {-1.25f + x * .5f, .25f, .15f}, {0, 0, -1});
    require(strong.destruction->pendingCollapse(2) == 4,
            "support distance 1 keeps the cell next to the column and drops the rest");
    strong.step(20);
    require(strong.destruction->aliveCells(2) == 3, "the anchored column and one overhang remain");

    // Free-standing objects keep their largest connected island.
    auto freeWall = destructible(2, {0, .25f, 0}, {2.5f, .5f, .3f}, "wall-free", woodPath);
    Rig loose({floorEntity(), freeWall}, content);
    (void)loose.destruction->applyDamage(2, 100, DamageType::Bullet, {-.5f, .25f, .15f},
                                         {0, 0, -1});
    require(loose.destruction->pendingCollapse(2) == 1,
            "cutting a free-standing wall drops the smaller island only (pending " +
                std::to_string(loose.destruction->pendingCollapse(2)) + ", alive " +
                std::to_string(loose.destruction->aliveCells(2)) + ")");
    // The per-object override turns an anchored preset free-standing.
    auto overridden = destructible(2, {0, .25f, 0}, {2.5f, .5f, .3f}, "wall", woodPath);
    overridden.destructible->anchor = scene::DestructibleAnchor::Free;
    overridden.destructible->healthScale = 2;
    Rig overrideRig({floorEntity(), overridden}, content);
    (void)overrideRig.destruction->applyDamage(2, 100, DamageType::Bullet, {-.5f, .25f, .15f},
                                               {0, 0, -1});
    require(overrideRig.destruction->aliveCells(2) == 4 &&
                overrideRig.destruction->pendingCollapse(2) == 1,
            "health-scale doubles cell health and the anchor override applies");
}

void objectSupport() {
    auto content = makeContent();
    auto top = destructible(3, {0, 1.5f, 0}, {1, 1, 1}, "concrete", concretePath);
    top.meshAsset = "props/crate.fpsmesh";
    Rig rig({floorEntity(), destructible(2, {0, .5f, 0}, {1, 1, 1}, "wood", woodPath), top,
             box(4, {5, .5f, 0}, {1, 1, 1}),
             destructible(5, {5, 1.5f, 0}, {1, 1, 1}, "wood", woodPath)},
            content);
    (void)rig.destruction->applyDamage(2, 500, DamageType::Bullet, {}, {});
    rig.step(1);
    const auto events = rig.destruction->takeEvents();
    require(count(events, DestructionEvent::Kind::Collapsed) == 1 &&
                std::find(rig.destruction->hidden().begin(), rig.destruction->hidden().end(), 3) !=
                    rig.destruction->hidden().end(),
            "the object resting on the destroyed one loses support and collapses");
    require(!rig.world->bodyPosition(3), "its static body is replaced by a falling piece");
    const auto &render = rig.destruction->entities(*rig.world);
    require(std::any_of(render.begin(), render.end(),
                        [](const auto &e) { return e.meshAsset == "props/crate.fpsmesh"; }),
            "the collapsed object keeps its own mesh");
    require(rig.destruction->stage(5) == DestructionStage::Intact,
            "objects resting on intact geometry are unaffected");
}

void explosionChain() {
    auto content = makeContent();
    std::vector<scene::Entity> entities{floorEntity()};
    for (std::uint64_t i = 0; i < 3; ++i) {
        auto barrel = destructible(10 + i, {static_cast<float>(i) * 3, .45f, 0}, {.6f, .9f, .6f},
                                   "barrel", metalPath);
        scene::ExplosiveComponent explosive;
        explosive.radius = 4;
        explosive.damage = 320;
        explosive.delay = .1f;
        explosive.impulse = 600;
        explosive.effect = "fx/boom.fpsfx";
        explosive.sound = "c/boom.fpscue";
        barrel.explosive = explosive;
        entities.push_back(barrel);
    }
    auto crate = box(20, {1.5f, .25f, 2}, {.5f, .5f, .5f}, scene::ColliderMotion::Dynamic);
    crate.collider.massKg = 10;
    entities.push_back(crate);
    entities.push_back(destructible(30, {9.5f, 1, 0}, {4, 2, .3f}, "wall", concretePath));
    Rig rig(entities, content);
    auto &d = *rig.destruction;
    require(d.applyDamage(10, 50, DamageType::Bullet, {0, .45f, .3f}, {0, 0, -1}),
            "the first barrel is shot");
    std::vector<std::uint64_t> order;
    bool pushed = false;
    std::size_t effects = 0, booms = 0;
    for (int tick = 0; tick < 90; ++tick) {
        rig.step(1);
        for (const auto &explosion : d.takeExplosions())
            order.push_back(explosion.entity);
        for (const auto &effect : d.takeEffects())
            effects += effect.effect == content->effectHandle("fx/boom.fpsfx") ? 1 : 0;
        for (const auto &sound : d.takeSounds())
            booms += sound.cue == content->cueHandle("c/boom.fpscue") ? 1 : 0;
        if (const auto velocity = rig.world->bodyVelocity(20))
            pushed = pushed || std::abs(velocity->x) + std::abs(velocity->y) > .5f;
    }
    require(order == std::vector<std::uint64_t>{10, 11, 12},
            "each detonation sets off the next barrel (chain reaction, staggered by delay)");
    require(effects == 3 && booms == 3, "every explosion plays its effect and sound");
    require(pushed, "the blast impulse pushes nearby dynamic bodies");
    require(d.aliveCells(30) < d.cellCount(30),
            "explosive damage (x3 on concrete) blows a hole in the wall");
    require(d.cellAlive(30, 7, 3, 0) == true, "cells outside the blast radius survive");
}

void metalDents() {
    auto content = makeContent();
    Rig rig({floorEntity(), destructible(2, {0, .5f, 0}, {.6f, 1, .6f}, "metal", metalPath)},
            content);
    auto &d = *rig.destruction;
    require(d.applyDamage(2, 6000, DamageType::Bullet, {0, .5f, .3f}, {0, 0, -1}), "metal is hit");
    rig.step(1);
    require(d.broken().empty() && rig.world->bodyPosition(2), "Dent mode never breaks");
    require(count(d.takeEvents(), DestructionEvent::Kind::Dented) == 1 &&
                d.takeEffects().front().effect == content->effectHandle("fx/dent.fpsfx"),
            "a dent event plays the preset's dent effect");
    require(d.health(2) == 5000, "a dent restores health");
}

void sceneRoundTripAndMigration() {
    TemporaryRoot root;
    scene::Scene document;
    const auto plain = document.create("Plain", {}, true, {1, 1, 1, 1}, 1, 0);
    const auto barrel = document.create("Barrel", {{0, 1, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0);
    scene::DestructibleComponent settings;
    settings.preset = "destruction/explosive-barrel.fpsdestruct";
    settings.healthScale = 1.5f;
    settings.anchor = scene::DestructibleAnchor::Free;
    settings.cellSize = .75f;
    scene::ExplosiveComponent explosive;
    explosive.radius = 6;
    explosive.effect = "fx/explosion.fpsfx";
    explosive.sound = "audio/cues/explosion.fpscue";
    document.find(barrel)->destructible = settings;
    document.find(barrel)->explosive = explosive;
    document.find(barrel)->collider.physicalMaterial = "physics/materials/metal.fpsphysmat";
    const auto path = root.path / "level.fps";
    document.save(path);
    const auto text = read(path);
    require(text.rfind("fps-scene 19\n", 0) == 0, "scenes save as version 19");
    require(text.find("physical-material \"physics/materials/metal.fpsphysmat\"\n") !=
                    std::string::npos &&
                text.find("destructible 1 1 \"destruction/explosive-barrel.fpsdestruct\" 1.5 2 "
                          "0.75\n") != std::string::npos &&
                text.find("explosive 1 1 6 ") != std::string::npos,
            "material, destructible preset and explosive records are written");
    const auto loaded = scene::Scene::load(path);
    require(loaded.sameContent(document) && !loaded.find(plain)->destructible &&
                loaded.find(barrel)->explosive == explosive,
            "v14 records round-trip");
    auto changed = loaded;
    changed.find(barrel)->explosive->damage = 1;
    require(!changed.sameContent(loaded), "sameContent compares explosive settings");

    // v13: numeric surface ids and inline destruction tuning migrate to asset references.
    write(root.path / "v13.fps",
          "fps-scene 13\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\n"
          "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0 0.2 0 2 1 4294967295 0 0.05 0.05 1 0 0 0 0\n"
          "parent 0\nasset \"\"\ntexture \"\"\ngameobject \"\"\nweapon-overrides 0\neditor 0\n"
          "destructible 1 1 2 300 8 20000 15 3 1 1 1.5 0.3 0 1\nend\n");
    const auto migrated = scene::Scene::load(root.path / "v13.fps");
    const auto &crate = migrated.entities().front();
    require(crate.collider.physicalMaterial == "physics/materials/wood.fpsphysmat" &&
                crate.collider.layer == 1 && crate.collider.mask == 0xffffffffu,
            "surface id 2 migrates to the wood physical material, other collider fields kept");
    require(crate.destructible &&
                crate.destructible->preset == "destruction/concrete.fpsdestruct" &&
                std::abs(crate.destructible->healthScale - .5f) < 1e-6f && !crate.explosive,
            "concrete tuning migrates to the concrete preset with its health as a scale");
    const auto header = "fps-scene 14\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\n"
                        "mesh 1 1 1 1 1 1 0\ncollider 1 0 1 1 0 0.2 0 1 4294967295 0 0.05 0.05 "
                        "1 0 0 0 0\nparent 0\nasset \"\"\ntexture \"\"\ngameobject \"\"\n"
                        "weapon-overrides 0\neditor 0\n";
    write(root.path / "bad-preset.fps", std::string(header) +
                                            "destructible 1 1 \"d/x.txt\" 1 0 0\nexplosive 0\n"
                                            "physical-material \"\"\nend\n");
    rejects([&] { (void)scene::Scene::load(root.path / "bad-preset.fps"); }, "preset");
    write(root.path / "bad-explosive.fps",
          std::string(header) + "destructible 0\nexplosive 1 1 0 300 1 600 0.1 \"\" \"\" 1\n"
                                "physical-material \"\"\nend\n");
    rejects([&] { (void)scene::Scene::load(root.path / "bad-explosive.fps"); }, "explosive radius");
    write(root.path / "bad-material.fps",
          std::string(header) +
              "destructible 0\nexplosive 0\nphysical-material \"../x.fpsphysmat\"\n"
              "end\n");
    rejects([&] { (void)scene::Scene::load(root.path / "bad-material.fps"); }, "physical material");
    write(root.path / "missing.fps", std::string(header) + "destructible 0\nend\n");
    rejects([&] { (void)scene::Scene::load(root.path / "missing.fps"); }, "truncated");
}

void blueprintRoundTripAndMigration() {
    TemporaryRoot root;
    resources::ResourceManager resources(root.path);
    scene::ColliderComponent collider;
    collider.physicalMaterial = "physics/materials/metal.fpsphysmat";
    scene::DestructibleComponent destructibleSettings;
    destructibleSettings.preset = "destruction/explosive-barrel.fpsdestruct";
    scene::ExplosiveComponent explosive;
    explosive.effect = "fx/explosion.fpsfx";
    const scene::GameObjectBlueprint blueprint{"Barrel",
                                               {collider, destructibleSettings, explosive}};
    scene::saveGameObjectBlueprint(root.path / "barrel.fpsobj", blueprint);
    const auto text = read(root.path / "barrel.fpsobj");
    require(text.rfind("fps-game-object 7\n", 0) == 0 &&
                text.find("physical-material \"physics/materials/metal.fpsphysmat\"\n") !=
                    std::string::npos &&
                text.find("component explosive\nenabled 1\nradius 5\n") != std::string::npos,
            "v3 Blueprints write physical materials and the explosive component");
    require(scene::loadGameObjectBlueprint(resources, "barrel.fpsobj") == blueprint,
            "the v3 Blueprint round-trips");
    // v2: surface-id + inline destructible tuning.
    write(root.path / "legacy.fpsobj",
          "fps-game-object 2\nname \"Pane\"\ncomponent collider\nshape 1\nmotion 0\ncollision 1\n"
          "query 1\nfriction 0.2\nrestitution 0\nsurface-id 5\nendcomponent\ncomponent "
          "destructible\nenabled 1\nmaterial 0\nhealth 10\nfragments 24\nimpulse-threshold 25\n"
          "debris-lifetime 4\ndebris-fade 1\ndebris-collision 1\nmass-scale 1\nbreak-impulse 4\n"
          "spread 0.9\nsplinter 0.2\nfractures 1\nendcomponent\n");
    const auto legacy = scene::loadGameObjectBlueprint(resources, "legacy.fpsobj");
    const auto &legacyCollider = std::get<scene::ColliderComponent>(legacy.components[0]);
    const auto &legacyDestructible = std::get<scene::DestructibleComponent>(legacy.components[1]);
    require(legacyCollider.physicalMaterial == "physics/materials/glass.fpsphysmat",
            "surface id 5 migrates to the glass physical material");
    require(legacyDestructible.preset == "destruction/glass.fpsdestruct" &&
                std::abs(legacyDestructible.healthScale - .5f) < 1e-6f,
            "glass tuning migrates to the glass preset with health 10/20");
    write(root.path / "early-explosive.fpsobj",
          "fps-game-object 2\nname \"Early\"\ncomponent explosive\nenabled 1\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "early-explosive.fpsobj"); },
            "requires fps-game-object version 3");
    write(
        root.path / "duplicate.fpsobj",
        "fps-game-object 3\nname \"Dup\"\ncomponent explosive\nradius 2\nradius 3\nendcomponent\n");
    rejects([&] { (void)scene::loadGameObjectBlueprint(resources, "duplicate.fpsobj"); },
            "duplicate field");
    auto invalid = blueprint;
    std::get<scene::ExplosiveComponent>(invalid.components[2]).radius = 0;
    require(scene::validate(invalid).front().code == "explosive.radius",
            "validation names the out-of-range explosive field");
    std::get<scene::DestructibleComponent>(invalid.components[1]).preset = "";
    require(scene::validate(invalid).front().code == "destructible.preset",
            "a destructible needs a preset asset");
    // Instances inherit Blueprint settings unless the scene entity overrides them.
    scene::Entity instance;
    instance.id = 9;
    instance.name = "Instance";
    instance.gameObject = scene::GameObjectInstance{"barrel.fpsobj", {}};
    auto resolved = scene::resolveGameObjectInstance(resources, instance);
    require(resolved.entity.destructible == destructibleSettings &&
                resolved.entity.explosive == explosive &&
                resolved.entity.collider.physicalMaterial == collider.physicalMaterial,
            "instances inherit destruction, explosive and material");
    instance.explosive = scene::ExplosiveComponent{};
    instance.explosive->enabled = false;
    instance.collider.physicalMaterial = "physics/materials/wood.fpsphysmat";
    resolved = scene::resolveGameObjectInstance(resources, instance);
    require(!resolved.entity.explosive->enabled &&
                resolved.entity.collider.physicalMaterial == "physics/materials/wood.fpsphysmat",
            "instance overrides win");
}

// ADR 0049: per-field Collider overrides on Blueprint instances persist in scene v15, resolve over
// the Blueprint (later Blueprint edits still reach inherited fields) and drive physics.
void colliderInstanceOverrides() {
    TemporaryRoot root;
    resources::ResourceManager resources(root.path);
    scene::ColliderComponent collider;
    collider.physicalMaterial = "physics/materials/metal.fpsphysmat";
    scene::saveGameObjectBlueprint(root.path / "crate.fpsobj", {"Crate", {collider}});
    scene::Scene level;
    const auto inherited = level.create("Inherited", {{0, 1, 0}}, false, {1, 1, 1, 1}, 1, 0,
                                        scene::disabledCollider());
    level.setGameObjectInstance(inherited, "crate.fpsobj");
    const auto overridden = level.create("Overridden", {{4, 1, 0}}, false, {1, 1, 1, 1}, 1, 0,
                                         scene::disabledCollider());
    scene::ColliderComponent values;
    values.motion = scene::ColliderMotion::Dynamic;
    values.massKg = 5;
    values.friction = 1.5f;
    values.mask = 3;
    values.physicalMaterial = "physics/materials/wood.fpsphysmat";
    scene::GameObjectOverrides overrides;
    const std::uint32_t fields = scene::ColliderFieldMotion | scene::ColliderFieldMass |
                                 scene::ColliderFieldFriction | scene::ColliderFieldResponses |
                                 scene::ColliderFieldPhysicalMaterial;
    overrides.collider.set(fields, values);
    level.setGameObjectInstance(overridden, "crate.fpsobj", overrides);

    // Scene v15 round trip.
    const auto path = root.path / "level.fps";
    level.save(path);
    const auto text = read(path);
    require(text.rfind("fps-scene 19\n", 0) == 0 &&
                text.find("collider-overrides 0\nlight 0\naudio 0\nend\n") != std::string::npos &&
                text.find("collider-overrides " + std::to_string(fields) + " ") !=
                    std::string::npos,
            "scene v15 writes empty and populated collider-overrides records");
    const auto loaded = scene::Scene::load(path);
    require(loaded.sameContent(level) &&
                loaded.find(overridden)->gameObject->overrides.collider == overrides.collider &&
                loaded.find(inherited)->gameObject->overrides.collider.empty(),
            "collider overrides round-trip");

    // The resolver applies overrides over the Blueprint's values, field by field.
    auto a = scene::resolveGameObjectInstance(resources, *loaded.find(inherited)).entity;
    auto b = scene::resolveGameObjectInstance(resources, *loaded.find(overridden)).entity;
    require(a.collider.motion == scene::ColliderMotion::Static &&
                std::abs(a.collider.friction - .2f) < 1e-6f &&
                a.collider.physicalMaterial == collider.physicalMaterial,
            "an instance without overrides inherits the Blueprint collider");
    require(b.collider.motion == scene::ColliderMotion::Dynamic && b.collider.massKg == 5 &&
                std::abs(b.collider.friction - 1.5f) < 1e-6f && b.collider.mask == 3 &&
                b.collider.physicalMaterial == values.physicalMaterial &&
                b.collider.restitution == 0 && b.collider.layer == 1,
            "overridden fields win, the rest is inherited");

    // Physics uses the resolved (overridden) values.
    {
        const std::vector<scene::Entity> entities{a, b};
        physics::World world(entities);
        const auto mass = world.bodyMass(b.id);
        require(!world.bodyMass(a.id) && mass && std::abs(*mass - 5) < 1e-3f,
                "the overridden Dynamic motion and 5 kg mass reach the physics body");
    }

    // A Blueprint edit reaches inherited fields but never overridden ones.
    collider.restitution = .5f;
    collider.friction = .1f;
    scene::saveGameObjectBlueprint(root.path / "crate.fpsobj", {"Crate", {collider}});
    (void)resources.reloadGameObject("crate.fpsobj");
    b = scene::resolveGameObjectInstance(resources, *loaded.find(overridden)).entity;
    require(std::abs(b.collider.restitution - .5f) < 1e-6f &&
                std::abs(b.collider.friction - 1.5f) < 1e-6f,
            "Blueprint edits flow into non-overridden fields only");

    // Reset one field, then all of them.
    auto edited = loaded;
    auto &instanceOverrides = edited.find(overridden)->gameObject->overrides.collider;
    instanceOverrides.reset(scene::ColliderFieldFriction);
    require(!(instanceOverrides.fields & scene::ColliderFieldFriction) &&
                instanceOverrides.values.friction == scene::ColliderComponent{}.friction,
            "reset clears the field and its stored value");
    b = scene::resolveGameObjectInstance(resources, *edited.find(overridden)).entity;
    require(std::abs(b.collider.friction - .1f) < 1e-6f && b.collider.massKg == 5,
            "a reset field returns to the Blueprint value");
    instanceOverrides.reset(scene::allColliderFields);
    edited.save(path);
    require(read(path).find("collider-overrides " + std::to_string(fields)) == std::string::npos,
            "reset-all writes no overrides");
    b = scene::resolveGameObjectInstance(resources, *scene::Scene::load(path).find(overridden))
            .entity;
    require(b.collider.motion == scene::ColliderMotion::Static &&
                b.collider.physicalMaterial == collider.physicalMaterial,
            "after reset-all the instance matches the Blueprint");

    // The ADR 0048 instance material record still applies, but a collider override wins.
    scene::Entity legacy = *loaded.find(overridden);
    legacy.collider.physicalMaterial = "physics/materials/glass.fpsphysmat";
    require(scene::resolveGameObjectInstance(resources, legacy).entity.collider.physicalMaterial ==
                values.physicalMaterial,
            "a physical-material override beats the legacy instance record");
    legacy.gameObject->overrides.collider = {};
    require(scene::resolveGameObjectInstance(resources, legacy).entity.collider.physicalMaterial ==
                "physics/materials/glass.fpsphysmat",
            "the legacy instance material record still applies");

    // v14 migrates to "inherit everything"; malformed records are rejected.
    const std::string v14 =
        "fps-scene 14\nentity 4 Crate\ntransform 0 0 0 1 1 1 0 0 0\nmesh 0 1 1 1 1 1 0\n"
        "collider 0 0 0 0 0 0.2 0 1 4294967295 0 0.05 0.05 1 0 0 0 0\nparent 0\nasset \"\"\n"
        "texture \"\"\ngameobject \"crate.fpsobj\"\nweapon-overrides 0\neditor 0\n"
        "destructible 0\nexplosive 0\nphysical-material \"\"\n";
    write(root.path / "v14.fps", v14 + "end\n");
    const auto migrated = scene::Scene::load(root.path / "v14.fps");
    require(migrated.entities().front().gameObject &&
                migrated.entities().front().gameObject->overrides.collider.empty(),
            "v14 instances migrate without collider overrides");
    const auto v15 = [&](const std::string &record) {
        std::string body = v14 + record + "\nend\n";
        body.replace(0, std::string("fps-scene 14").size(), "fps-scene 15");
        return body;
    };
    write(root.path / "bad-friction.fps",
          v15("collider-overrides 32 1 0 1 1 1 4294967295 9 0 \"\" 0 0.05 0.05 1 0 0 0 0"));
    rejects([&] { (void)scene::Scene::load(root.path / "bad-friction.fps"); }, "friction");
    write(root.path / "bad-trailing.fps", v15("collider-overrides 0 7"));
    rejects([&] { (void)scene::Scene::load(root.path / "bad-trailing.fps"); }, "trailing");
    auto plainText = v15("collider-overrides 32 1 0 1 1 1 4294967295 1 0 \"\" 0 0.05 0.05 1 0 0 "
                         "0 0");
    plainText.replace(plainText.find("gameobject \"crate.fpsobj\""),
                      std::string("gameobject \"crate.fpsobj\"").size(), "gameobject \"\"");
    write(root.path / "plain.fps", plainText);
    rejects([&] { (void)scene::Scene::load(root.path / "plain.fps"); }, "game-object resource");
}

void starterLevel(const std::filesystem::path &assets) {
    resources::ResourceManager resources(assets);
    const auto level = scene::Scene::load(assets.parent_path() / "scenes/starter_arena.fps");
    auto entities = level.worldEntities();
    for (auto &entity : entities)
        if (entity.gameObject)
            entity = scene::resolveGameObjectInstance(resources, entity).entity;
    std::vector<std::string> diagnostics;
    const auto content = gameplay::loadGameplayContent(resources, entities, {}, diagnostics);
    require(diagnostics.empty(),
            "starter content resolves: " + (diagnostics.empty() ? "" : diagnostics.front()));
    for (const auto &entity : entities) {
        const bool solid =
            entity.collider.shape != scene::ColliderShape::None && entity.collider.collisionEnabled;
        if (solid)
            require(content->materialHandle(entity.collider.physicalMaterial) != 0,
                    "every arena collider names a shipped physical material: " + entity.name);
        const bool breakable = entity.destructible && entity.destructible->enabled;
        if (entity.name == "CenterCover" || entity.name == "CenterCoverRear" ||
            entity.name == "CenterCoverCrate" || entity.name == "StarterBot" ||
            entity.collider.target != 0)
            require(!breakable, "bot/nav cover and targets stay indestructible: " + entity.name);
    }
    Rig rig(entities, std::const_pointer_cast<gameplay::GameplayContent>(content));
    std::size_t walls = 0, explosives = 0;
    for (const auto &entity : entities) {
        walls += rig.destruction->cellCount(entity.id) > 0 ? 1 : 0;
        explosives += entity.explosive && entity.explosive->enabled ? 1 : 0;
    }
    require(walls >= 3, "the breach structure's walls use local cell destruction");
    require(explosives >= 5, "explosive barrels are placed in the arena");
    rig.step(180);
    require(rig.destruction->broken().empty() && rig.destruction->hidden().empty(),
            "nothing in the starter arena breaks on its own");
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_destruction_tests <source-assets-root>");
        fragmentGeneration();
        damageTypeMultipliers();
        stageTransitions();
        impulseBreaks();
        debrisBudgetAndPersistence();
        localCellDestruction();
        structuralCollapse();
        objectSupport();
        explosionChain();
        metalDents();
        sceneRoundTripAndMigration();
        blueprintRoundTripAndMigration();
        colliderInstanceOverrides();
        starterLevel(argv[1]);
        std::cout << "destruction verified\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "destruction test failed: " << error.what() << '\n';
        return 1;
    }
}
