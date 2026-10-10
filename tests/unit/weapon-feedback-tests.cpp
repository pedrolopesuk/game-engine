#include "engine/audio/audio-system.hpp"
#include "engine/audio/sound-cue-player.hpp"
#include "engine/gameplay/destruction.hpp"
#include "engine/gameplay/gameplay-content.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/vfx/effects.hpp"
#include "gameplay/fps/combat.hpp"
#include "gameplay/fps/weapon-feedback.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Data-driven weapon feedback (ADR 0046/0048): the effect runtime plays Effect assets with the
// counts, lifetimes and pool caps the data specifies; surfaces come only from Physical Materials.

namespace {

using namespace fps::gameplay;
using fps::audio::SoundRequest;
using fps::core::Vec3;
using fps::vfx::EffectSpawn;
using fps::vfx::EffectSystem;
namespace scene = fps::scene;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

float distance(Vec3 a, Vec3 b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) +
                     (a.z - b.z) * (a.z - b.z));
}

std::size_t countSounds(std::span<const SoundRequest> sounds, std::uint32_t cue) {
    return static_cast<std::size_t>(std::count_if(
        sounds.begin(), sounds.end(), [&](const SoundRequest &s) { return s.cue == cue; }));
}

// --- Effect runtime driven purely by asset values ---------------------------------------------

scene::EmitterAsset burst(int count, float minLife, float maxLife) {
    scene::EmitterAsset emitter;
    emitter.type = scene::EmitterType::Burst;
    emitter.count = {static_cast<float>(count), static_cast<float>(count)};
    emitter.lifetime = {minLife, maxLife};
    emitter.speed = {1, 2};
    emitter.gravity = 0;
    return emitter;
}

void effectRuntimeFollowsAssets() {
    scene::ProjectSettingsAsset settings;
    settings.maxParticles = 10;
    settings.maxDecals = 3;
    settings.maxTracers = 2;
    settings.maxFlashParts = 1;
    auto content = std::make_shared<GameplayContent>(settings);
    scene::EffectAsset sparks;
    sparks.name = "Sparks";
    sparks.emitters.push_back(burst(4, .2f, .3f));
    const auto sparksHandle = content->addEffect("fx/sparks.fpsfx", sparks);
    scene::EffectAsset decal;
    decal.name = "Hole";
    scene::EmitterAsset hole;
    hole.type = scene::EmitterType::Decal;
    hole.lifetime = {0, 0};
    decal.emitters.push_back(hole);
    const auto decalHandle = content->addEffect("fx/hole.fpsfx", decal);
    scene::EffectAsset delayed;
    delayed.name = "Delayed";
    auto late = burst(2, 1, 1);
    late.delay = {.5f, .5f};
    delayed.emitters.push_back(late);
    auto never = burst(5, 1, 1);
    never.probability = 0;
    delayed.emitters.push_back(never);
    const auto delayedHandle = content->addEffect("fx/delayed.fpsfx", delayed);

    EffectSystem system(content, 11);
    EffectSpawn spawn;
    spawn.effect = sparksHandle;
    spawn.position = {0, 1, 0};
    system.spawn(spawn);
    require(system.activeParticles() == 4, "count comes from the emitter's count range");
    for (const float life : system.particleLifetimes())
        require(life >= .2f && life <= .3f, "lifetimes are sampled inside the asset's range");
    system.spawn(spawn);
    system.spawn(spawn);
    require(system.activeParticles() == 10, "the particle pool is capped by project settings");
    system.advance(.31f);
    require(system.activeParticles() == 0, "every particle expires by its maximum lifetime");

    spawn.effect = decalHandle;
    for (int i = 0; i < 5; ++i)
        system.spawn(spawn);
    require(system.activeDecals() == 3, "decals recycle inside the settings' decal budget");
    spawn.decals = false;
    system.reset();
    system.spawn(spawn);
    require(system.activeDecals() == 0, "decal emitters skip movable/breakable surfaces");

    spawn.effect = delayedHandle;
    spawn.decals = true;
    system.spawn(spawn);
    require(system.activeParticles() == 0, "delayed emitters wait; probability 0 never fires");
    system.advance(.3f);
    require(system.activeParticles() == 0, "still waiting before the spawn delay");
    system.advance(.3f);
    require(system.activeParticles() == 2, "the delayed emitter appears after its delay");

    // Sounds queue with their delay and are emitted once.
    system.reset();
    system.playSound(5, {0, 0, 0}, .25f);
    system.advance(.1f);
    require(system.sounds().empty() && system.pendingSounds() == 1, "sound waits for its delay");
    system.advance(.2f);
    require(system.sounds().size() == 1 && system.sounds()[0].cue == 5, "then plays once");
    system.advance(.1f);
    require(system.sounds().empty(), "a played sound is not repeated");
    bool threw = false;
    try {
        system.advance(-1);
    } catch (const std::invalid_argument &) {
        threw = true;
    }
    require(threw, "negative steps are rejected");
}

// --- Weapon feedback with the shipped sandbox content -----------------------------------------

struct Shipped {
    std::shared_ptr<GameplayContent> content;
    scene::WeaponComponent weapon;
};

Shipped loadShipped(const std::filesystem::path &assets) {
    fps::resources::ResourceManager resources(assets);
    Shipped shipped;
    shipped.weapon = scene::loadWeaponComponent(resources, "test-rifle.fpsobj");
    std::vector<std::string> diagnostics;
    const std::array<scene::WeaponComponent, 1> weapons{shipped.weapon};
    std::vector<scene::Entity> entities(4);
    entities[0].collider.physicalMaterial = "physics/materials/target.fpsphysmat";
    entities[0].destructible = scene::DestructibleComponent{};
    entities[0].destructible->preset = "destruction/wood.fpsdestruct";
    entities[1].collider.physicalMaterial = "physics/materials/metal.fpsphysmat";
    entities[2].collider.physicalMaterial = "physics/materials/glass.fpsphysmat";
    entities[3].collider.physicalMaterial = "physics/materials/wood.fpsphysmat";
    shipped.content = loadGameplayContent(resources, entities, weapons, diagnostics);
    require(diagnostics.empty(), "shipped content loads without diagnostics: " +
                                     (diagnostics.empty() ? std::string() : diagnostics.front()));
    return shipped;
}

FeedbackView viewWithShot(Vec3 end, bool hit, std::uint32_t surface, std::uint64_t entity = 0,
                          std::uint32_t target = 0) {
    FeedbackView view;
    view.camera.position = {0, 1.6f, 0};
    view.muzzle = {.1f, 1.5f, -.5f};
    view.weapon = {29, 90, false, 0, 0};
    CombatEvents::Shot shot;
    shot.end = end;
    shot.hit = hit;
    shot.direction = {0, 0, -1};
    shot.normal = {0, 0, 1};
    shot.entity = entity;
    shot.surfaceId = surface;
    shot.target = target;
    shot.damaged = target != 0;
    view.combat.shots = 1;
    view.combat.shotEnds.push_back(shot);
    return view;
}

void weaponEffectsFromAssets(const Shipped &shipped) {
    const auto &content = *shipped.content;
    WeaponFeedback feedback(shipped.content, 7);
    feedback.setWeapon(shipped.weapon);
    const auto concrete = content.materialHandle("physics/materials/concrete.fpsphysmat");
    require(concrete != 0 && content.defaultMaterial() == concrete,
            "the project default physical material is concrete");
    const Vec3 end{.1f, 1.5f, -60.5f};
    feedback.advance(viewWithShot(end, true, concrete), 1.f / 60);
    const auto *flash = content.effect(content.effectHandle(shipped.weapon.muzzleEffect));
    require(flash && feedback.activeFlashes() == flash->emitters.size(),
            "the muzzle flash spawns one part per flash emitter of its asset");
    require(feedback.activeTracers() == 1, "the tracer asset spawns one streak");
    require(feedback.activeDecals() == 1, "concrete's decal effect leaves a bullet hole");
    const auto fire = content.cueHandle(shipped.weapon.fireSound);
    require(countSounds(feedback.sounds(), fire) == 1, "the weapon's fire cue plays once");
    const Vec3 muzzle{.1f, 1.5f, -.5f};
    const auto first = feedback.tracerHead(0);
    require(distance(first, muzzle) < 2.f, "the tracer starts at the muzzle");
    FeedbackView idle;
    idle.camera.position = {0, 1.6f, 0};
    idle.muzzle = muzzle;
    feedback.advance(idle, 1.f / 60);
    const auto *tracerAsset = content.effect(content.effectHandle(shipped.weapon.tracerEffect));
    const float speed = tracerAsset->emitters.front().speed.min;
    require(std::abs(distance(feedback.tracerHead(0), muzzle) - distance(first, muzzle) -
                     speed / 60) < .05f,
            "the tracer head travels at the asset's speed");
    // Casing cue arrives with its effect's sound delay; impact cue after its distance delay.
    const auto casing = content.cueHandle("audio/cues/shell-casing.fpscue");
    const auto impact = content.cueHandle("audio/cues/impact-concrete.fpscue");
    int casingFrames = 0, impactFrames = 0;
    for (int frame = 1; frame <= 60; ++frame) {
        feedback.advance(idle, 1.f / 60);
        if (countSounds(feedback.sounds(), casing))
            casingFrames = frame;
        if (countSounds(feedback.sounds(), impact))
            impactFrames = frame;
    }
    require(casingFrames >= 20 && casingFrames <= 35, "the casing lands after .38-.55 s");
    require(impactFrames >= 5 && impactFrames <= 9, "the impact is heard after ~.12 s");
    require(feedback.activeFlashes() == 0 && feedback.activeTracers() == 0,
            "flash and tracer expire by their asset lifetimes");
    require(feedback.activeDecals() == 1, "a permanent decal (lifetime 0) stays");
}

void surfacesComeOnlyFromMaterials(const Shipped &shipped) {
    const auto &content = *shipped.content;
    // Entity names that used to drive guessing ("crate", "barrel", "window") are irrelevant.
    std::vector<scene::Entity> entities(3);
    entities[0].id = 2;
    entities[0].name = "WoodenCrateBarrelWindow";
    entities[1].id = 3;
    entities[1].name = "Wall";
    entities[1].collider.physicalMaterial = "physics/materials/metal.fpsphysmat";
    entities[2].id = 4;
    entities[2].name = "Pane";
    entities[2].collider.physicalMaterial = "physics/materials/glass.fpsphysmat";
    content.prepare(entities);
    const auto concrete = content.materialHandle("physics/materials/concrete.fpsphysmat");
    const auto metal = content.materialHandle("physics/materials/metal.fpsphysmat");
    require(entities[0].collider.surfaceId == concrete,
            "an unassigned collider gets the project default, whatever its name says");
    require(entities[1].collider.surfaceId == metal &&
                entities[1].collider.friction == content.material(metal)->friction,
            "an assigned material decides surface and friction");
    require(content.material(entities[2].collider.surfaceId)->surface == scene::SurfaceType::Glass,
            "glass resolves through its material asset");
    // Feedback chooses impact cues purely from the surface slot.
    WeaponFeedback feedback(shipped.content, 3);
    feedback.setWeapon(shipped.weapon);
    feedback.setScene(entities);
    const auto metalCue = content.materialLinks(metal).impactSound;
    const auto concreteCue = content.materialLinks(concrete).impactSound;
    feedback.advance(viewWithShot({0, 1, -3}, true, metal, 3), 1.f / 60);
    bool heardMetal = false, heardConcrete = false;
    for (int frame = 0; frame < 20; ++frame) {
        heardMetal = heardMetal || countSounds(feedback.sounds(), metalCue) > 0;
        heardConcrete = heardConcrete || countSounds(feedback.sounds(), concreteCue) > 0;
        feedback.advance({}, 1.f / 60);
    }
    require(heardMetal && !heardConcrete, "a metal surface slot plays the metal impact cue");
    // Targets and movable/breakable surfaces never get decals.
    const auto target = content.materialHandle("physics/materials/target.fpsphysmat");
    feedback.reset();
    feedback.advance(viewWithShot({0, 1, -3}, true, target, 9, 1), 1.f / 60);
    require(feedback.activeDecals() == 0 && feedback.hitMarkerSeconds() > 0,
            "target hits show the hit marker and leave no decal");
    std::vector<scene::Entity> movable(1);
    movable[0].id = 5;
    movable[0].collider.motion = scene::ColliderMotion::Dynamic;
    feedback.setScene(movable);
    feedback.advance(viewWithShot({0, 1, -3}, true, concrete, 5), 1.f / 60);
    require(feedback.activeDecals() == 0, "dynamic props get particles only");
    feedback.advance(viewWithShot({0, 1, -3}, true, concrete, destructionCellBaseId + 3), 1.f / 60);
    require(feedback.activeDecals() == 0,
            "runtime destruction bodies (cell runs, debris) never receive decals");
}

void tracerEveryAndReloadCues(const Shipped &shipped) {
    auto weapon = shipped.weapon;
    weapon.tracerEvery = 3;
    WeaponFeedback feedback(shipped.content, 5);
    feedback.setWeapon(weapon);
    const auto concrete = shipped.content->defaultMaterial();
    int tracers = 0;
    for (int shot = 0; shot < 6; ++shot) {
        const auto before = feedback.activeTracers();
        feedback.advance(viewWithShot({0, 1.5f, -80}, true, concrete), 1.f / 600);
        tracers += feedback.activeTracers() > before ? 1 : 0;
    }
    require(tracers == 2, "tracer-every 3 draws a tracer on shots 1 and 4 only");
    // Reload choreography cues at the documented marks, each exactly once.
    const auto &content = *shipped.content;
    const std::array cues{content.cueHandle(weapon.reloadOutSound),
                          content.cueHandle(weapon.reloadInSound),
                          content.cueHandle(weapon.reloadBoltSound)};
    std::array<int, 3> heard{};
    FeedbackView reload;
    reload.weapon.reloading = true;
    for (int frame = 0; frame <= 120; ++frame) {
        reload.weapon.reloadRemaining = 2 - frame / 60.f;
        reload.reloadSeconds = 2;
        feedback.advance(reload, 1.f / 60);
        for (std::size_t i = 0; i < cues.size(); ++i)
            heard[i] += static_cast<int>(countSounds(feedback.sounds(), cues[i]));
    }
    require(heard == std::array<int, 3>{1, 1, 1}, "mag out, mag in and bolt play once each");
    FeedbackView dry;
    dry.combat.dryFire = true;
    feedback.advance(dry, 1.f / 60);
    require(countSounds(feedback.sounds(), content.cueHandle(weapon.dryFireSound)) == 1,
            "an empty trigger pull plays the dry-fire cue");
    require(feedback.shake().fovScale >= 1, "shake stays well formed");
}

void soundCuesFromAssets(const std::filesystem::path &assets, const Shipped &shipped) {
    fps::resources::ResourceManager resources(assets);
    fps::audio::SoundCuePlayer player(9);
    const auto missing = player.load(resources, shipped.content);
    require(missing.empty(), "every shipped cue clip is a valid CC0 WAV");
    const auto &content = *shipped.content;
    for (std::uint32_t cue = 1; cue <= content.cueCount(); ++cue)
        require(player.loaded(cue), "cue loaded: " + content.cuePath(cue));
    const auto shot = content.cueHandle(shipped.weapon.fireSound);
    const auto *asset = content.cue(shot);
    std::vector<std::size_t> clips;
    for (int i = 0; i < 4; ++i) {
        const auto resolved = player.resolve({shot, {1, 2, 3}, 1, 1});
        require(resolved && !resolved->options.spatial && resolved->options.priority == 20,
                "the rifle shot cue is non-spatial and top priority");
        require(resolved->options.gain >= asset->volume.min - 1e-4f &&
                    resolved->options.gain <= asset->volume.max + 1e-4f &&
                    resolved->options.pitch >= asset->pitch.min - 1e-4f &&
                    resolved->options.pitch <= asset->pitch.max + 1e-4f,
                "volume and pitch are sampled from the cue's ranges");
        clips.push_back(resolved->clip);
    }
    require(clips[0] != clips[1] && clips[0] == clips[2], "round-robin cycles the variations");
    const auto impact = content.cueHandle("audio/cues/impact-metal.fpscue");
    const auto resolved = player.resolve({impact, {1, 2, 3}, .5f, 1});
    require(resolved && resolved->options.spatial &&
                resolved->options.gain <= content.cue(impact)->volume.max * .5f + 1e-4f,
            "spatial cues carry position and request gain scaling");
    require(!player.resolve({0, {}, 1, 1}), "cue 0 is silent");
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_weapon_feedback_tests <source-assets-root>");
        effectRuntimeFollowsAssets();
        const auto shipped = loadShipped(argv[1]);
        weaponEffectsFromAssets(shipped);
        surfacesComeOnlyFromMaterials(shipped);
        tracerEveryAndReloadCues(shipped);
        soundCuesFromAssets(argv[1], shipped);
        std::cout << "weapon feedback verified\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "weapon feedback test failed: " << error.what() << '\n';
        return 1;
    }
}
