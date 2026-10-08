#include "engine/audio/audio-system.hpp"
#include "engine/physics/world.hpp"
#include "engine/resources/audio-clip.hpp"
#include "gameplay/fps/combat.hpp"
#include "gameplay/fps/weapon-audio.hpp"
#include "gameplay/fps/weapon-feedback.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace fps::gameplay;
using fps::core::Vec3;

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

float distance(Vec3 a, Vec3 b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) +
                     (a.z - b.z) * (a.z - b.z));
}

FeedbackView viewWithShot(Vec3 end, bool hit, std::uint64_t entity = 0, std::uint32_t target = 0) {
    FeedbackView view;
    view.camera.position = {0, 1.6f, 0};
    view.camera.yaw = 0;
    view.camera.pitch = 0;
    view.muzzle = {.1f, 1.5f, -.5f};
    view.weapon = {29, 90, false, 0, 0};
    CombatEvents::Shot shot;
    shot.end = end;
    shot.hit = hit;
    shot.direction = {0, 0, -1};
    shot.normal = {0, 0, 1};
    shot.entity = entity;
    shot.target = target;
    shot.damaged = target != 0;
    view.combat.shots = 1;
    view.combat.shotEnds.push_back(shot);
    return view;
}

std::size_t countSounds(const WeaponFeedback &feedback, SoundCue cue) {
    const auto sounds = feedback.sounds();
    return static_cast<std::size_t>(std::count_if(
        sounds.begin(), sounds.end(), [&](const SoundRequest &s) { return s.cue == cue; }));
}

fps::scene::Entity box(std::uint64_t id, std::string name, Vec3 position, Vec3 scale,
                       fps::scene::ColliderMotion motion) {
    fps::scene::Entity entity;
    entity.id = id;
    entity.name = std::move(name);
    entity.transform.position = position;
    entity.transform.scale = scale;
    entity.collider.motion = motion;
    return entity;
}

void surfaceClassification() {
    require(classifySurface(0, 7, "concrete wall") == SurfaceKind::Target,
            "damageable targets always classify as Target");
    require(classifySurface(surfaceWood, 0, "Steel Barrel") == SurfaceKind::Wood,
            "an explicit surface id wins over the name hint");
    require(classifySurface(surfaceMetal, 0, "") == SurfaceKind::Metal, "surface id 3 is metal");
    require(classifySurface(surfaceFlesh, 0, "") == SurfaceKind::Target, "surface id 4 is flesh");
    require(classifySurface(0, 0, "Wooden Crate third-party/polyhaven/wooden_crate_01") ==
                SurfaceKind::Wood,
            "crate/wood hints classify as wood");
    require(classifySurface(0, 0, "Steel Barrel barrel_03.gltf") == SurfaceKind::Metal,
            "barrel/steel hints classify as metal");
    require(classifySurface(0, 0, "Arena Wall") == SurfaceKind::Concrete,
            "unknown static geometry defaults to concrete");
}

void tracerTravelAndExpiry() {
    WeaponFeedback feedback(7);
    const Vec3 end{.1f, 1.5f, -60.5f};
    feedback.advance(viewWithShot(end, true), 1.f / 60);
    require(feedback.activeTracers() == 1, "a shot spawns one tracer");
    require(feedback.activeFlashes() == 1, "a shot spawns one muzzle flash");
    const Vec3 muzzle{.1f, 1.5f, -.5f};
    const auto first = feedback.tracerHead(0);
    require(distance(first, muzzle) < 2.f, "the tracer starts at the muzzle, not at the target");
    require(countSounds(feedback, SoundCue::Shot) == 1, "a shot requests one gunshot sound");
    FeedbackView idle;
    idle.camera.position = {0, 1.6f, 0};
    idle.muzzle = muzzle;
    feedback.advance(idle, 1.f / 60);
    const auto second = feedback.tracerHead(0);
    const float travelled = distance(second, muzzle) - distance(first, muzzle);
    require(std::abs(travelled - WeaponFeedback::tracerSpeed / 60) < .05f,
            "the tracer head travels at tracerSpeed toward the hit");
    require(feedback.activeFlashes() == 1, "flash is still lit after one frame");
    for (int i = 0; i < 3; ++i)
        feedback.advance(idle, 1.f / 60);
    require(feedback.activeFlashes() == 0, "muzzle flash expires after ~50 ms");
    int frames = 0;
    while (feedback.activeTracers() > 0 && frames < 120) {
        feedback.advance(idle, 1.f / 60);
        ++frames;
    }
    require(feedback.activeTracers() == 0, "the tracer expires once it reaches the impact");
    require(frames >= 4 && frames < 20, "a 60 m tracer is visible for a few frames");
    // Pausing (zero step) freezes everything.
    feedback.advance(viewWithShot(end, false), 1.f / 60);
    const auto before = feedback.tracerHead(0);
    feedback.advance(idle, 0);
    require(distance(before, feedback.tracerHead(0)) < 1e-5f, "a zero step freezes tracers");
    bool threw = false;
    try {
        feedback.advance(idle, -1);
    } catch (const std::invalid_argument &) {
        threw = true;
    }
    require(threw, "negative steps are rejected");
}

void particlesAndDecals() {
    WeaponFeedback feedback(11);
    const std::vector<fps::scene::Entity> scene{
        box(1, "Arena Wall", {0, 1, -10}, {10, 2, .2f}, fps::scene::ColliderMotion::Static),
        box(2, "Wooden Crate", {2, .5f, -5}, {1, 1, 1}, fps::scene::ColliderMotion::Dynamic)};
    feedback.setScene(scene);
    FeedbackView idle;
    idle.camera.position = {0, 1.6f, 0};
    idle.muzzle = {.1f, 1.5f, -.5f};

    feedback.advance(viewWithShot({0, 1.5f, -9.9f}, true, 1), 1.f / 60);
    require(feedback.activeParticles() > 2, "an impact spawns a particle burst");
    require(feedback.activeDecals() == 1, "a static hit leaves a bullet hole");
    require(countSounds(feedback, SoundCue::ImpactConcrete) == 0,
            "impact sound is delayed slightly behind the shot");
    feedback.advance(idle, .05f);
    require(countSounds(feedback, SoundCue::ImpactConcrete) == 1,
            "an untagged wall plays the concrete impact");

    feedback.advance(viewWithShot({2, .5f, -4.5f}, true, 2), 1.f / 60);
    require(feedback.activeDecals() == 1, "moving props never receive floating decals");
    feedback.advance(idle, .05f);
    require(countSounds(feedback, SoundCue::ImpactWood) == 1, "the crate plays a wood impact");

    feedback.advance(viewWithShot({0, 1.5f, -3}, true, 0, 5), 1.f / 60);
    require(feedback.hitMarkerSeconds() > 0, "a damaging hit shows the hit marker");
    require(feedback.activeDecals() == 1, "targets never receive decals");

    // Particles fall and expire; decals persist.
    for (int i = 0; i < 90; ++i)
        feedback.advance(idle, 1.f / 60);
    require(feedback.activeParticles() == 0, "every particle expires within its lifetime");
    require(feedback.activeDecals() == 1, "bullet holes persist");
    require(feedback.hitMarkerSeconds() == 0, "the hit marker fades");
    require(countSounds(feedback, SoundCue::ShellCasing) == 0, "casings already landed");

    // Ring buffers stay bounded under sustained fire.
    for (int i = 0; i < 200; ++i)
        feedback.advance(viewWithShot({static_cast<float>(i % 20) * .1f, 1.5f, -9.9f}, true, 1),
                         1.f / 60);
    require(feedback.activeDecals() == WeaponFeedback::maxDecals,
            "the decal ring buffer caps at maxDecals");
    require(feedback.activeParticles() <= WeaponFeedback::maxParticles, "particle pool is capped");
    require(feedback.activeTracers() <= WeaponFeedback::maxTracers, "tracer pool is capped");
    const auto &entities = feedback.entities();
    require(entities.size() <= WeaponFeedback::maxTracers + WeaponFeedback::maxFlashes * 3 +
                                   WeaponFeedback::maxParticles + WeaponFeedback::maxDecals,
            "render entities stay within the pool budget");
    for (const auto &entity : entities) {
        require(entity.id >= weaponFeedbackBaseId, "feedback entities use the reserved id range");
        require(entity.collider.shape == fps::scene::ColliderShape::None &&
                    !entity.collider.queryEnabled,
                "feedback entities never collide or block shots");
        require(std::isfinite(entity.transform.rotation.x) &&
                    std::isfinite(entity.transform.rotation.y) &&
                    std::isfinite(entity.transform.rotation.z),
                "feedback orientation is finite");
    }
    const auto shake = feedback.shake();
    require(shake.fovScale > 1 && std::isfinite(shake.pitch), "sustained fire shakes the camera");
    feedback.reset();
    require(feedback.activeDecals() == 0 && feedback.entities().empty(),
            "reset clears all effects");
}

void reloadAndDryFireSounds() {
    WeaponFeedback feedback(3);
    FeedbackView view;
    view.camera.position = {0, 1.6f, 0};
    view.reloadSeconds = 2;
    view.weapon = {0, 60, true, 2, 0};
    std::size_t magOut = 0, magIn = 0, bolt = 0;
    for (int i = 0; i <= 120; ++i) {
        view.weapon.reloadRemaining = 2 - i / 60.f;
        feedback.advance(view, 1.f / 60);
        magOut += countSounds(feedback, SoundCue::MagOut);
        magIn += countSounds(feedback, SoundCue::MagIn);
        bolt += countSounds(feedback, SoundCue::Bolt);
    }
    require(magOut == 1 && magIn == 1 && bolt == 1, "a reload plays mag out, mag in and bolt once");
    view.weapon = {0, 0, false, 0, 0};
    view.combat.dryFire = true;
    feedback.advance(view, 1.f / 60);
    require(countSounds(feedback, SoundCue::DryFire) == 1, "an empty trigger pull clicks");
}

void impulsesAndCombatSurface() {
    using fps::scene::ColliderMotion;
    std::vector<fps::scene::Entity> scene{
        box(10, "Floor", {0, -.5f, 0}, {40, 1, 40}, ColliderMotion::Static),
        box(11, "Crate", {0, .5f, -6}, {1, 1, 1}, ColliderMotion::Dynamic),
        box(12, "Lift", {3, .5f, -6}, {1, 1, 1}, ColliderMotion::Kinematic),
        box(13, "Wall", {-3, .5f, -6}, {1, 1, 1}, ColliderMotion::Static)};
    fps::physics::World world(scene, {{0, 0, 3}});
    fps::scene::WeaponComponent weapon;
    weapon.damage = 10;
    weapon.fireInterval = .1f;
    weapon.magazine = 2;
    weapon.reserve = 0;
    weapon.reloadSeconds = 1;
    weapon.range = 100;
    Combat combat(weapon, std::vector<float>{100});
    const auto events = combat.tick(world, {0, .5f, 0}, {0, 0, -1}, true, false, 1.f / 60);
    require(events.shots == 1 && events.shotEnds.size() == 1 && events.shotEnds[0].hit,
            "the shot hits the crate");
    const auto &shot = events.shotEnds[0];
    require(shot.entity == 11, "the shot reports the hit entity");
    require(shot.normal.z > .9f, "the hit normal faces the shooter");
    require(std::abs(shot.end.z + 5.5f) < .01f, "the hit point is on the crate face");

    require(applyShotImpulses(world, events) == 1, "the dynamic crate is pushed");
    const auto velocity = world.bodyVelocity(11);
    require(velocity && velocity->z < -.1f, "the crate moves along the shot");

    CombatEvents others;
    for (const std::uint64_t entity : {12ull, 13ull, 10ull, 999ull}) {
        CombatEvents::Shot s;
        s.hit = true;
        s.entity = entity;
        s.end = {0, .5f, -5.5f};
        s.direction = {0, 0, -1};
        others.shotEnds.push_back(s);
    }
    require(applyShotImpulses(world, others) == 0,
            "static, kinematic and unknown bodies never receive impulses");
    require(!world.applyImpulse(13, {-3, .5f, -5.5f}, {0, 0, -10}),
            "applyImpulse refuses static bodies");

    const auto light = shotImpulse({0, 0, -1}, 4);
    const auto heavy = shotImpulse({0, 0, -1}, 400);
    require(std::abs(light.z / 4) > std::abs(heavy.z / 400),
            "light props get a larger velocity change than heavy ones");
    require(std::abs(heavy.z / 400) >= .25f - 1e-4f && std::abs(light.z / 4) <= 6 + 1e-4f,
            "velocity change stays within the clamp");
    const auto none = shotImpulse({0, 0, -1}, 0);
    require(none.x == 0 && none.y == 0 && none.z == 0, "zero mass yields no impulse");

    // Dry fire: empty magazine with no reserve clicks on the press edge only.
    (void)combat.tick(world, {0, .5f, 0}, {0, 0, -1}, false, false, 1.f / 60);
    (void)combat.tick(world, {0, .5f, 0}, {0, 0, -1}, true, false, .2f);
    require(combat.weapon().magazine == 0, "magazine emptied");
    (void)combat.tick(world, {0, .5f, 0}, {0, 0, -1}, false, false, 1.f / 60);
    const auto click = combat.tick(world, {0, .5f, 0}, {0, 0, -1}, true, false, 1.f / 60);
    require(click.dryFire, "pressing the trigger on an empty weapon dry-fires");
    const auto held = combat.tick(world, {0, .5f, 0}, {0, 0, -1}, true, false, 1.f / 60);
    require(!held.dryFire, "holding the trigger does not repeat the click");
}

void audioPitchAndAssets(const std::filesystem::path &assets) {
    auto clip = std::make_shared<fps::resources::AudioClip>();
    clip->sampleRate = 48000;
    clip->frameCount = 4800;
    clip->durationSeconds = .1;
    clip->pcm.assign(4800, 1000);
    fps::audio::AudioSystem audio(false);
    const auto normal = audio.play(clip, {.pitch = 1});
    const auto fast = audio.play(clip, {.pitch = 2});
    require(normal && fast, "pitched voices start");
    std::vector<float> block(2600 * 2);
    audio.renderOffline(block);
    require(audio.state(fast.handle) == fps::audio::PlaybackState::Completed,
            "pitch 2 plays a clip in half the time");
    require(audio.state(normal.handle) == fps::audio::PlaybackState::Playing,
            "pitch 1 keeps the original duration");
    require(!audio.play(clip, {.pitch = 3}), "out-of-range pitch is rejected");

    for (std::size_t cue = 0; cue < static_cast<std::size_t>(SoundCue::Count); ++cue) {
        const auto paths = WeaponAudio::clipPaths(static_cast<SoundCue>(cue));
        require(!paths.empty(), "every sound cue has at least one clip");
        for (const auto &path : paths) {
            const auto loaded = fps::resources::loadAudioClip(assets, path);
            require(loaded.frameCount > 0 && loaded.durationSeconds < 2,
                    "weapon clip must be a short mono PCM16 WAV: " + path);
        }
    }
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_weapon_feedback_tests <source-assets-root>");
        surfaceClassification();
        tracerTravelAndExpiry();
        particlesAndDecals();
        reloadAndDryFireSounds();
        impulsesAndCombatSurface();
        audioPitchAndAssets(argv[1]);
        std::cout << "weapon feedback verified\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "weapon feedback test failed: " << error.what() << '\n';
        return 1;
    }
}
