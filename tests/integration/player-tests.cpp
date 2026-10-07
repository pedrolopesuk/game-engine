#include "engine/core/timing.hpp"
#include "engine/physics/world.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/game-object-blueprint.hpp"
#include "engine/scene/scene.hpp"
#include "gameplay/fps/body-sync.hpp"
#include "gameplay/fps/player.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
template <typename Function> void rejects(Function function, const char *message) {
    try {
        function();
    } catch (const std::exception &error) {
        require(std::string(error.what()).find(message) != std::string::npos,
                "wrong rejection cause");
        return;
    }
    throw std::runtime_error("invalid physics/player data was accepted");
}

struct TemporaryRoot {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("fps-player-tests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TemporaryRoot() {
        require(std::filesystem::create_directory(path), "new fixture root required");
    }
    ~TemporaryRoot() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

fps::gameplay::PlayerFrame simulate(unsigned rate) {
    fps::gameplay::Player player;
    fps::core::InputState input;
    input.setFocused(true);
    input.setButton(fps::core::InputButton::A, true);
    fps::gameplay::PlayerFrame state;
    for (unsigned frame = 0; frame < rate; ++frame) {
        input.beginFrame();
        state = player.advance(input, 1.0 / rate);
    }
    require(state.ticks == 60, "one second must produce sixty ticks at every render rate");
    require(std::abs(state.state.feet.x + 4) < .02f, "movement must travel four meters per second");
    return state;
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_player_tests <built-assets-root>");
        using namespace fps;
        const auto tuning = gameplay::loadPlayerConfig(argv[1]);
        // User-authored tuning may change without recompiling; golden movement tests below
        // use explicit default configs, while this verifies the built asset's actual consumer.
        {
            gameplay::Player configured(tuning);
            core::InputState inactive;
            require(configured.advance(inactive, 0).ticks == 0,
                    "configured player must initialize without advancing a zero-delta frame");
        }
        core::FixedStepper budget;
        const auto stalled = budget.advance(.25);
        require(stalled.count == 8 && std::abs(stalled.droppedSeconds - 7.0 / 60) < 1e-8 &&
                    stalled.alpha < 1e-6,
                "stall budget must drop excess whole ticks");
        require(budget.advance(0).count == 0, "dropped backlog must not be caught up later");
        rejects([&] { budget.advance(-1); }, "clamped delta");
        rejects([&] { budget.advance(std::numeric_limits<double>::quiet_NaN()); }, "clamped delta");
        rejects([] { core::FixedStepper invalid(0); }, "fixed step");
        const auto thirty = simulate(30);
        for (const auto rate : {60u, 120u, 144u}) {
            const auto other = simulate(rate);
            require(std::abs(other.state.feet.x - thirty.state.feet.x) < 1e-5f &&
                        std::abs(other.state.feet.y - thirty.state.feet.y) < 1e-5f,
                    "render frequency must not change physical position");
        }
        {
            physics::World fall({{2, 3, 2}, 9.81f, 5});
            physics::World independent;
            for (int tick = 0; tick < 180; ++tick) {
                fall.step({}, false);
                independent.step({}, false);
            }
            require(fall.state().grounded && std::abs(fall.state().feet.y) < .04f,
                    "falling character must land on floor, not pass through it");
            require(independent.state().grounded,
                    "concurrent worlds must retain shared type registration");
        }
        {
            physics::World world;
            for (int tick = 0; tick < 180; ++tick) {
                world.step({0, 0, -8}, false);
            }
            require(world.state().feet.z > .02f && world.state().feet.z < .15f,
                    "player must stop at near object's front face with capsule radius");
            require(world.state().grounded, "wall contact must preserve floor grounding");
            world.reset();
            for (int tick = 0; tick < 180; ++tick) {
                world.step({8, 0, 0}, false);
            }
            require(world.state().feet.x < 7.6f && world.state().feet.x > 7.4f,
                    "player must collide with perimeter wall, not leave arena");
            rejects([&] { world.step({0, 1, 0}, false); }, "horizontal velocity");
        }
        {
            gameplay::Player heading;
            core::InputState pointing;
            pointing.setFocused(true);
            pointing.setButton(core::InputButton::W, true);
            pointing.addMouseMotion(628.3185f, 0);
            const auto looked = heading.advance(pointing, 0);
            require(std::abs(looked.camera.yaw + 1.5707963f) < 1e-5f,
                    "look must use counts/sensitivity even without a tick");
            gameplay::PlayerFrame frame;
            for (int i = 0; i < 30; ++i) {
                pointing.beginFrame();
                frame = heading.advance(pointing, 1.0 / 60);
            }
            require(std::abs(frame.state.feet.x - 2) < .02f &&
                        std::abs(frame.state.feet.z - 3) < .02f,
                    "physical W movement must follow camera yaw");
            gameplay::PlayerConfig invertedConfig;
            invertedConfig.invertLook = true;
            gameplay::Player inverted(invertedConfig);
            pointing.beginFrame();
            pointing.addMouseMotion(0, 100);
            require(std::abs(inverted.advance(pointing, 0).camera.pitch - .13f) < 1e-5f,
                    "inversion must reverse vertical look without delta scaling");
            gameplay::Player sprinting;
            pointing.setFocused(false);
            pointing.setFocused(true);
            pointing.beginFrame();
            pointing.setButton(core::InputButton::A, true);
            pointing.setButton(core::InputButton::LeftShift, true);
            for (int i = 0; i < 30; ++i) {
                pointing.beginFrame();
                frame = sprinting.advance(pointing, 1.0 / 60);
            }
            require(std::abs(frame.state.feet.x + 4) < .02f, "sprint must use configured speed");
        }
        gameplay::Player player;
        core::InputState input;
        input.setFocused(true);
        player.advance(input, 1.0 / 60);
        input.beginFrame();
        input.setButton(core::InputButton::Space, true);
        require(player.advance(input, 0).ticks == 1, "jump render frame may have no tick");
        input.beginFrame();
        auto jumped = player.advance(input, 1.0 / 60);
        require(jumped.state.velocity.y > 4 && !jumped.state.grounded,
                "buffered Space press must start a physical jump on the next tick");
        float peak = jumped.state.feet.y;
        for (int tick = 0; tick < 180; ++tick) {
            input.beginFrame();
            if (tick == 12) {
                input.setButton(core::InputButton::Space, false);
                input.setButton(core::InputButton::Space, true);
            }
            const auto frame = player.advance(input, 1.0 / 60);
            peak = std::max(peak, frame.state.feet.y);
            jumped = frame;
        }
        require(
            peak > 1 && peak < 1.35f && jumped.state.grounded &&
                std::abs(jumped.state.feet.y) < .04f,
            "airborne press must not add a second jump; held jump must land without auto-bouncing");
        input.beginFrame();
        input.setButton(core::InputButton::Space, false);
        input.setButton(core::InputButton::Space, true);
        player.advance(input, 0);
        input.setFocused(false);
        input.beginFrame();
        const auto cancelled = player.advance(input, 1.0 / 60);
        require(cancelled.state.grounded, "focus loss must cancel buffered jump");
        input.setFocused(true);
        input.beginFrame();
        input.setButton(core::InputButton::A, true);
        input.setButton(core::InputButton::W, true);
        gameplay::Player diagonal;
        const auto start = diagonal.advance(input, 0).state.feet;
        for (int i = 0; i < 30; ++i) {
            input.beginFrame();
            jumped = diagonal.advance(input, 1.0 / 60);
        }
        const auto dx = jumped.state.feet.x - start.x;
        const auto dz = jumped.state.feet.z - start.z;
        require(std::abs(std::sqrt(dx * dx + dz * dz) - 2) < .02f,
                "diagonal speed must be normalized");
        input.setFocused(false);
        input.beginFrame();
        const auto stopped = diagonal.advance(input, 1.0 / 60);
        require(stopped.state.velocity.x == 0 && stopped.state.velocity.z == 0,
                "focus loss must stop horizontal intent");
        input.setFocused(true);
        input.beginFrame();
        input.setButton(core::InputButton::F, true);
        const auto reset = diagonal.advance(input, 1.0 / 60);
        require(std::abs(reset.state.feet.x) < .01f && reset.state.feet.z == 3,
                "reset action must restore spawn on a tick");
        TemporaryRoot fixture;
        rejects([&] { gameplay::loadPlayerConfig(fixture.path); }, "missing or inaccessible");
        const std::string valid = "version=1\nspeed=4\nsprint-speed=8\njump-speed=5\ngravity=9."
                                  "81\nsensitivity=0.0025\ninvert-look=0\n";
        for (const auto &invalid :
             {std::string("version=2\n"), valid + std::string(4096, '#'), valid + "speed=3\n",
              valid + "unknown=2\n", std::string("version=1\nspeed=nan\n")}) {
            {
                std::ofstream file(fixture.path / "player.cfg");
                file << invalid;
            }
            rejects([&] { gameplay::loadPlayerConfig(fixture.path); },
                    "player configuration failed");
        }
        {
            std::ofstream file(fixture.path / "player.cfg");
            file << valid;
        }
        require(gameplay::loadPlayerConfig(fixture.path).speed == 4,
                "configuration recovery must work");
        auto invalid = tuning;
        invalid.gravity = std::numeric_limits<float>::infinity();
        rejects([&] { gameplay::Player rejected(invalid); }, "finite ranges");

        resources::ResourceManager weaponResources(argv[1]);
        const auto weapon = scene::loadWeaponComponent(weaponResources, "test-rifle.fpsobj");
        const auto legacyWeapon = gameplay::loadWeaponConfig(argv[1]);
        require(weapon.magazine == 30 && weapon.damage == 25,
                "Blueprint WeaponComponent must supply the built weapon tuning");
        require(legacyWeapon.magazine == weapon.magazine && legacyWeapon.damage == weapon.damage,
                "legacy weapon.cfg compatibility must map to the same typed component");
        rejects([&] { gameplay::Combat bad(weapon, std::vector<float>{}); }, "at least one target");
        {
            gameplay::Player shooter({}, weapon);
            core::InputState in;
            in.setFocused(true);
            in.addMouseMotion(0, -101); // raise the default pitch onto the elevated center target
            auto frame = shooter.advance(in, 0);
            require(frame.targets.size() == 3 && frame.weapon.magazine == 30,
                    "spawn must have three living targets and a full magazine");
            in.beginFrame();
            in.setButton(core::InputButton::MouseLeft, true);
            frame = shooter.advance(in, 1.0 / 60);
            require(frame.combat.shots == 1 && frame.combat.hits == 1 &&
                        frame.targets[1].health == 75,
                    "one shot must hit the center target exactly once");
            int kills = frame.combat.kills;
            for (int i = 0; i < 60; ++i) {
                in.beginFrame();
                frame = shooter.advance(in, 1.0 / 60);
                kills += frame.combat.kills;
            }
            require(frame.targets[1].alive == false && frame.targets[1].health == 0,
                    "sustained fire must destroy the target");
            require(kills == 1, "a destroyed target must die exactly once");
            require(frame.weapon.magazine >= 15 && frame.weapon.magazine <= 25,
                    "one second of cadence must consume about ten rounds");
            in.beginFrame();
            in.setButton(core::InputButton::MouseLeft, false);
            in.setButton(core::InputButton::R, true);
            frame = shooter.advance(in, 1.0 / 60);
            require(frame.weapon.reloading, "R must start a reload on the next tick");
            const int reserveBefore = frame.weapon.reserve;
            in.beginFrame();
            in.setButton(core::InputButton::R, false);
            for (int i = 0; i < 130; ++i) {
                in.beginFrame();
                frame = shooter.advance(in, 1.0 / 60);
            }
            require(!frame.weapon.reloading && frame.weapon.magazine == 30 &&
                        frame.weapon.reserve < reserveBefore,
                    "reload must refill the magazine from reserve");
            for (int i = 0; i < 280; ++i) {
                in.beginFrame();
                in.setButton(core::InputButton::MouseLeft, true);
                frame = shooter.advance(in, 1.0 / 60);
            }
            require(frame.weapon.reloading,
                    "emptying the magazine must trigger an automatic reload");
            for (int i = 0; i < 130; ++i) {
                in.beginFrame();
                in.setButton(core::InputButton::MouseLeft, false);
                frame = shooter.advance(in, 1.0 / 60);
            }
            require(!frame.weapon.reloading && frame.weapon.magazine == 30,
                    "an empty magazine must refill without a manual reload press");
        }
        {
            gameplay::Player blocked({}, weapon);
            core::InputState in;
            in.setFocused(true);
            in.addMouseMotion(0, 5000); // clamp pitch fully down onto the floor
            in.beginFrame();
            in.setButton(core::InputButton::MouseLeft, true);
            const auto frame = blocked.advance(in, 1.0 / 60);
            require(frame.combat.shots == 1 && frame.combat.hits == 0,
                    "world geometry must block shots from damaging targets");
        }
        TemporaryRoot weaponFixture;
        rejects([&] { gameplay::loadWeaponConfig(weaponFixture.path); }, "missing or inaccessible");
        const std::string validWeapon =
            "version=1\nname=rifle\ndamage=25\nfire-interval=0.1\nmagazine=30\nreserve=90\n"
            "reload-seconds=2\nrange=100\n";
        for (const auto &bad :
             {std::string("version=9\n"), validWeapon + "damage=0\n", validWeapon + "extra=1\n"}) {
            {
                std::ofstream file(weaponFixture.path / "weapon.cfg");
                file << bad;
            }
            rejects([&] { gameplay::loadWeaponConfig(weaponFixture.path); },
                    "weapon configuration failed");
        }
        {
            // Scene-authored world: entities become colliders; raycast reports world vs target.
            auto authored = scene::Scene::defaultArena();
            physics::World world(authored.entities());
            physics::World same(authored.entities());
            for (int tick = 0; tick < 60; ++tick) {
                world.step({}, false);
                same.step({}, false);
            }
            require(world.state().grounded && std::abs(world.state().feet.y) < .05f,
                    "scene floor collider must support the character");
            // A shot from the walkway toward the middle target board must report that
            // entity/target.
            const auto from = core::Vec3{0, 3.2f, 0};
            const auto toward = core::Vec3{0, 0, -1};
            const auto hit = world.raycast(from, toward, 100);
            require(hit && hit->target != 0 && hit->entity != 0,
                    "scene raycast must report the damageable target's entity and id");
            // An entity with no collider must not block or be hit.
            scene::Scene sparse;
            const auto floor = sparse.create(
                "floor", {{0, -.1f, 0}, {20, .2f, 20}}, true, {.2f, .2f, .2f, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Static, true, true, 0});
            sparse.create("ghost", {{0, 1, 0}, {1, 1, 1}}, true, {1, 1, 1, 1}, 1, 0,
                          scene::disabledCollider());
            physics::World sparseWorld(sparse.entities());
            for (int tick = 0; tick < 90; ++tick) {
                sparseWorld.step({}, false);
            }
            const auto above = sparseWorld.state();
            require(above.grounded && std::abs(above.feet.y) < .05f,
                    "a collider-less actor must neither block nor support the player");
            require(!sparseWorld.raycast({0, 1, 3}, {0, 0, -1}, 10),
                    "a collider-less actor must not be hit by raycasts");
            require(sparse.find(floor)->collider.shape == scene::ColliderShape::Box,
                    "explicit collider must be stored on the entity");
        }
        {
            // Play over the authored scene: targets keep their scene ids and board positions.
            auto authored = scene::Scene::defaultArena();
            gameplay::Player scenePlayer(authored.entities(), {}, weapon);
            core::InputState in;
            in.setFocused(true);
            in.addMouseMotion(0, -101); // raise pitch onto the elevated center target
            auto frame = scenePlayer.advance(in, 0);
            require(frame.targets.size() == 3, "scene play must report its three targets");
            in.beginFrame();
            in.setButton(core::InputButton::MouseLeft, true);
            frame = scenePlayer.advance(in, 1.0 / 60);
            require(frame.combat.shots == 1 && frame.combat.hits == 1,
                    "scene-driven play must hit its authored target boards");
            const auto damaged = std::count_if(frame.targets.begin(), frame.targets.end(),
                                               [](const gameplay::TargetState &t) {
                                                   return t.maxHealth == 100 && t.health == 75;
                                               });
            require(damaged == 1, "scene play must damage exactly one authored target by 25");
        }
        {
            auto authored = scene::Scene::defaultArena();
            const auto group =
                authored.create("group", {}, false, {1, 1, 1, 1}, 1, 0, scene::disabledCollider());
            const auto target = std::find_if(
                authored.entities().begin(), authored.entities().end(),
                [](const scene::Entity &entity) { return entity.collider.target == 2; });
            require(target != authored.entities().end(), "center target fixture must exist");
            const auto targetEntity = target->id;
            authored.setParent(targetEntity, group);
            auto moved = authored.find(group)->transform;
            moved.position.x = 4;
            authored.setLocalTransform(group, moved);
            physics::World world(authored.worldEntities());
            const auto hit = world.raycast({4, 3.2f, 0}, {0, 0, -1}, 100);
            require(hit && hit->entity == targetEntity && hit->target == 2,
                    "Play colliders must inherit hierarchy world poses and retain authored ids");
            const auto oldLocation = world.raycast({0, 3.2f, 0}, {0, 0, -1}, 100);
            require(!oldLocation || oldLocation->target != 2,
                    "parented target must not leave a collider at its old local pose");
        }
        {
            {
                // Degenerate editor scales (thin plane boxes, near-zero scale, capsules
                // shorter than their width) must build valid bodies instead of asserting.
                scene::Scene degenerate;
                const auto plane = degenerate.create(
                    "plane", {{0, 0, 0}, {10, .02f, 10}}, false, {1, 1, 1, 1}, 1, 0,
                    {scene::ColliderShape::Box, scene::ColliderMotion::Static, true, true, 0});
                degenerate.create(
                    "flat-dynamic", {{0, 2, 0}, {1, .0005f, 1}}, false, {1, 1, 1, 1}, 1, 0,
                    {scene::ColliderShape::Box, scene::ColliderMotion::Dynamic, true, true, 0});
                degenerate.create(
                    "tiny-sphere", {{3, 2, 0}, {.001f, 1, 1}}, false, {1, 1, 1, 1}, 1, 0,
                    {scene::ColliderShape::Sphere, scene::ColliderMotion::Dynamic, true, true, 0});
                degenerate.create(
                    "squat-capsule", {{-3, 2, 0}, {2, 1, 2}}, false, {1, 1, 1, 1}, 1, 0,
                    {scene::ColliderShape::Capsule, scene::ColliderMotion::Dynamic, true, true, 0});
                physics::World world(degenerate.entities());
                for (int i = 0; i < 30; ++i)
                    world.step({}, false);
                require(world.raycast({4, 1, 4}, {0, -1, 0}, 2).has_value() &&
                            world.raycast({4, 1, 4}, {0, -1, 0}, 2)->entity == plane,
                        "a thin plane box collider must be created and hit by queries");
            }
            scene::Scene queryScene;
            const auto box = queryScene.create(
                "query-target", {{0, 0, 0}, {2, 2, 2}}, false, {1, 1, 1, 1}, 1, 9,
                {scene::ColliderShape::Box, scene::ColliderMotion::Static, true, true, 9});
            auto *authoredBox = queryScene.find(box);
            authoredBox->collider.layer = 2;
            authoredBox->collider.mask = 1;
            authoredBox->collider.surfaceId = 11;
            authoredBox->collider.friction = .7f;
            authoredBox->collider.restitution = .25f;
            const auto unqueryable = queryScene.create(
                "not-queryable", {{5, 0, 0}, {2, 2, 2}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Static, true, false, 0});
            physics::World world(queryScene.entities());
            const physics::QueryFilter matches{1, 2, 0};
            const auto ray = world.raycast({0, 0, 4}, {0, 0, -1}, 10, matches);
            require(ray && ray->entity == box && ray->target == 9 && ray->surfaceId == 11 &&
                        ray->friction == .7f && ray->restitution == .25f,
                    "query raycast must return entity, target, surface and collider material");
            require(!world.raycast({0, 0, 4}, {0, 0, -1}, 10, {1, 1, 0}) &&
                        !world.raycast({0, 0, 4}, {0, 0, -1}, 10, {2, 2, 0}) &&
                        !world.raycast({0, 0, 4}, {0, 0, -1}, 10, {1, 2, box}) &&
                        !world.raycast({5, 0, 4}, {0, 0, -1}, 10),
                    "query mask and ignored entity must exclude matching bodies");
            const auto sphere = world.sweepSphere({0, 0, 4}, .25f, {0, 0, -1}, 10, matches);
            const auto capsule = world.sweepCapsule({0, 0, 4}, .25f, 1.5f, {0, 0, -1}, 10, matches);
            require(sphere && capsule && sphere->entity == box && capsule->entity == box &&
                        sphere->distance < ray->distance && capsule->distance < ray->distance,
                    "sphere and capsule shape casts must stop at the nearer expanded surface");
            const auto overlaps = world.overlapSphere({0, 0, 0}, .25f, matches);
            require(overlaps.size() == 1 && overlaps.front().entity == box &&
                        overlaps.front().surfaceId == 11 && overlaps.front().friction == .7f,
                    "sphere overlap must report matching bodies and material metadata");
            const auto debug = world.exportDebugDraw();
            require(debug.shapes.size() == 2 && debug.shapes.front().entity == box &&
                        debug.shapes.back().entity == unqueryable && debug.lines.size() == 24,
                    "debug export must include authored collider shapes and box wire lines");
            rejects([&] { world.raycast({0, 0, 4}, {0, 0, -1}, 10, {3, 2, 0}); },
                    "exactly one nonzero bit");
            rejects([&] { world.sweepSphere({0, 0, 4}, 0, {0, 0, -1}, 10); }, "radius");
            rejects([&] { world.sweepCapsule({0, 0, 4}, .5f, .5f, {0, 0, -1}, 10); }, "dimensions");
            rejects([&] { world.overlapSphere({0, 0, 0}, -1); }, "center/radius");
        }
        {
            scene::Scene jointScene;
            const auto first = jointScene.create(
                "joint-a", {{-1, 4, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Dynamic, true, true, 0});
            const auto second = jointScene.create(
                "joint-b", {{1, 4, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Dynamic, true, true, 0});
            physics::World world(jointScene.entities());
            require(!world.createFixedJoint(first, first) &&
                        !world.createFixedJoint(first, 99999) &&
                        world.createFixedJoint(first, second),
                    "fixed joint creation must reject invalid endpoints and accept valid bodies");
            for (int tick = 0; tick < 120; ++tick)
                world.step({}, false);
            const auto a = world.bodyPosition(first);
            const auto b = world.bodyPosition(second);
            require(a && b &&
                        std::abs(std::sqrt((a->x - b->x) * (a->x - b->x) +
                                           (a->y - b->y) * (a->y - b->y) +
                                           (a->z - b->z) * (a->z - b->z)) -
                                 2) < .08f,
                    "fixed joint must keep dynamic bodies at a stable relative separation");
        }
        {
            // Dynamic scene bodies fall, bounce on a 0-restitution floor (max combine, ADR 0036)
            // and are written back to runtime entities; static/no-collision bodies never move.
            scene::Scene bounceScene;
            const auto floor = bounceScene.create(
                "floor", {{0, -.5f, 0}, {20, 1, 20}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Static, true, true, 0});
            const auto ball = bounceScene.create(
                "bouncy", {{0, 3.5f, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Dynamic, true, true, 0});
            bounceScene.find(ball)->collider.restitution = 1;
            const auto ghost = bounceScene.create(
                "ghost", {{3, 3, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Dynamic, false, true, 0});
            const auto pillar = bounceScene.create(
                "pillar", {{-3, 2, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Static, true, true, 0});
            auto runtime = bounceScene.worldEntities();
            physics::World world(runtime, {{8, 0, 8}, 9.81f, 5});
            const auto initial = world.dynamicBodyTransforms();
            require(std::none_of(initial.begin(), initial.end(),
                                 [&](const auto &body) {
                                     return body.entity == floor || body.entity == pillar;
                                 }),
                    "static bodies must never be reported for write-back");
            float lowest = 10, peakAfterContact = 0;
            bool contacted = false;
            for (int tick = 0; tick < 240; ++tick) {
                world.step({}, false);
                const auto bodies = world.dynamicBodyTransforms();
                gameplay::applyBodyTransforms(runtime, bodies);
                const auto found = std::find_if(runtime.begin(), runtime.end(),
                                                [&](const auto &item) { return item.id == ball; });
                const float bottom = found->transform.position.y - .5f;
                lowest = std::min(lowest, bottom);
                if (bottom < .05f)
                    contacted = true;
                else if (contacted)
                    peakAfterContact = std::max(peakAfterContact, bottom);
            }
            require(lowest < .05f && contacted, "dynamic box must fall onto the static floor");
            require(peakAfterContact > 1.5f, "restitution 1 must bounce the box visibly upward");
            for (const auto &entity : runtime) {
                if (entity.id == floor)
                    require(entity.transform.position.y == -.5f, "static floor must not move");
                if (entity.id == pillar)
                    require(entity.transform.position.y == 2, "static entity must not move");
                if (entity.id == ghost)
                    require(entity.transform.position.y == 3,
                            "no-collision dynamic entity must not fall through the world");
            }
            require(bounceScene.find(ball)->transform.position.y == 3.5f,
                    "write-back must target the runtime copy, never the authored scene");
            scene::Scene hierarchical = bounceScene;
            gameplay::applyBodyTransforms(
                hierarchical, std::vector<physics::BodyTransform>{{ball, {1, 2, 3}, {0, .5f, 0}}});
            require(hierarchical.worldTransform(ball).position.y == 2 &&
                        hierarchical.worldTransform(ball).rotation.y == .5f,
                    "scene write-back must set the simulated world pose");
        }
        {
            // ADR 0038 body physics: gravity factor, damping and explicit mass on Dynamic bodies.
            const scene::Collider dynamicBox{scene::ColliderShape::Box,
                                             scene::ColliderMotion::Dynamic, true, true, 0};
            scene::Scene bodyScene;
            const auto floating = bodyScene.create("floating", {{-20, 5, 0}, {1, 1, 1}}, false,
                                                   {1, 1, 1, 1}, 1, 0, dynamicBox);
            bodyScene.find(floating)->collider.enableGravity = false;
            const auto freeFall = bodyScene.create("free-fall", {{-10, 50, 0}, {1, 1, 1}}, false,
                                                   {1, 1, 1, 1}, 1, 0, dynamicBox);
            bodyScene.find(freeFall)->collider.linearDamping = 0;
            const auto damped = bodyScene.create("damped", {{0, 50, 0}, {1, 1, 1}}, false,
                                                 {1, 1, 1, 1}, 1, 0, dynamicBox);
            bodyScene.find(damped)->collider.linearDamping = 10;
            const auto explicitMass = bodyScene.create("explicit", {{10, 5, 0}, {1, 1, 1}}, false,
                                                       {1, 1, 1, 1}, 1, 0, dynamicBox);
            bodyScene.find(explicitMass)->collider.massKg = 42;
            const auto automatic = bodyScene.create("automatic", {{20, 5, 0}, {1, 2, 1}}, false,
                                                    {1, 1, 1, 1}, 1, 0, dynamicBox);
            const auto fixed = bodyScene.create(
                "static", {{30, 5, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0,
                {scene::ColliderShape::Box, scene::ColliderMotion::Static, true, true, 0});
            physics::World world(bodyScene.entities(), {{60, 0, 60}, 9.81f, 5});
            const auto explicitReported = world.bodyMass(explicitMass);
            const auto automaticReported = world.bodyMass(automatic);
            const auto automaticExpected = physics::automaticBodyMass(*bodyScene.find(automatic));
            require(explicitReported && std::abs(*explicitReported - 42) < .01f,
                    "explicit mass override must be reported by bodyMass");
            require(automaticReported && automaticExpected &&
                        std::abs(*automaticReported - *automaticExpected) <
                            *automaticExpected * .01f &&
                        std::abs(*automaticExpected - 2000) < 1,
                    "automatic mass must follow shape volume at 1000 kg/m^3");
            require(!world.bodyMass(fixed) && !world.bodyMass(99999),
                    "static or unknown bodies have no reported mass");
            for (int tick = 0; tick < 60; ++tick)
                world.step({}, false);
            require(std::abs(world.bodyPosition(floating)->y - 5) < .001f,
                    "a gravity-disabled dynamic body must stay at its height");
            const float freeDrop = 50 - world.bodyPosition(freeFall)->y;
            const float dampedDrop = 50 - world.bodyPosition(damped)->y;
            require(freeDrop > 4 && dampedDrop < freeDrop * .5f,
                    "high linear damping must fall clearly slower than zero damping");
        }
        {
            // Overlapping light sphere and heavy box (no gravity, no damping) push apart; the
            // heavy body must move much less than when the masses are swapped.
            const auto boxDisplacement = [](float boxMass, float sphereMass) {
                scene::Scene pushScene;
                scene::Collider box{scene::ColliderShape::Box, scene::ColliderMotion::Dynamic, true,
                                    true, 0};
                box.massKg = boxMass;
                box.enableGravity = false;
                box.linearDamping = 0;
                auto sphere = box;
                sphere.shape = scene::ColliderShape::Sphere;
                sphere.massKg = sphereMass;
                const auto boxId =
                    pushScene.create("box", {{0, 5, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1, 0, box);
                (void)pushScene.create("sphere", {{.7f, 5, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1,
                                       0, sphere);
                physics::World world(pushScene.entities(), {{60, 0, 60}, 9.81f, 5});
                for (int tick = 0; tick < 30; ++tick)
                    world.step({}, false);
                return std::abs(world.bodyPosition(boxId)->x);
            };
            const float heavyBox = boxDisplacement(1000, 1);
            const float lightBox = boxDisplacement(1, 1000);
            require(lightBox > .05f && heavyBox < lightBox * .1f,
                    "a heavy dynamic box must move much less than a light one when pushed");
        }
        {
            // ADR 0039 world physics: World Settings gravity, quadratic air drag, launch velocity.
            const auto fallDistance = [](float massKg, float drag, scene::WorldPhysics air,
                                         int ticks) {
                scene::Scene fallScene;
                scene::Collider box{scene::ColliderShape::Box, scene::ColliderMotion::Dynamic, true,
                                    true, 0};
                box.massKg = massKg;
                box.linearDamping = 0;
                box.dragCoefficient = drag;
                const auto id = fallScene.create("faller", {{0, 400, 0}, {1, 1, 1}}, false,
                                                 {1, 1, 1, 1}, 1, 0, box);
                physics::CharacterSettings settings{{60, 0, 60}, 9.81f, 5};
                settings.world = air;
                physics::World world(fallScene.entities(), settings);
                for (int tick = 0; tick < ticks; ++tick)
                    world.step({}, false);
                return 400 - world.bodyPosition(id)->y;
            };
            const float earthDrop = fallDistance(10, 0, {}, 60);
            const float moonDrop = fallDistance(10, 0, {-1.62f, 1.225f}, 60);
            require(std::abs(earthDrop - 4.9f) < .3f && std::abs(moonDrop - .81f) < .1f,
                    "World Settings gravity must set how far a dynamic body falls in one second");
            const float lightInAir = fallDistance(1, 1.05f, {-9.81f, 1.225f}, 120);
            const float heavyInAir = fallDistance(1000, 1.05f, {-9.81f, 1.225f}, 120);
            require(heavyInAir > 17 && lightInAir < heavyInAir * .6f,
                    "with air drag a 1000 kg box must fall farther than a 1 kg box of equal size");
            const float lightInVacuum = fallDistance(1, 1.05f, {-9.81f, 0}, 120);
            const float heavyInVacuum = fallDistance(1000, 1.05f, {-9.81f, 0}, 120);
            require(std::abs(lightInVacuum - heavyInVacuum) < .001f,
                    "in vacuum (air density 0) heavy and light boxes must fall equally");
            require(std::abs(fallDistance(1, 0, {-9.81f, 1.225f}, 120) - lightInVacuum) < .001f,
                    "drag coefficient 0 must leave the fall unchanged in air (legacy behavior)");
            scene::Entity sizing;
            sizing.collider.shape = scene::ColliderShape::Sphere;
            sizing.transform.scale = {2, 2, 2};
            require(std::abs(physics::dragReferenceArea(sizing) - 3.14159f) < .001f,
                    "sphere drag area must be pi r^2");

            scene::Scene launchScene;
            scene::Collider launched{scene::ColliderShape::Box, scene::ColliderMotion::Dynamic,
                                     true, true, 0};
            launched.enableGravity = false;
            launched.linearDamping = 0;
            launched.initialVelocity = {5, 0, -2};
            const auto launchedId = launchScene.create("launched", {{0, 5, 0}, {1, 1, 1}}, false,
                                                       {1, 1, 1, 1}, 1, 0, launched);
            physics::World launchWorld(launchScene.entities(), {{60, 0, 60}, 9.81f, 5});
            for (int tick = 0; tick < 60; ++tick)
                launchWorld.step({}, false);
            const auto launchedAt = *launchWorld.bodyPosition(launchedId);
            const auto launchedVelocity = *launchWorld.bodyVelocity(launchedId);
            require(std::abs(launchedAt.x - 5) < .05f && std::abs(launchedAt.z + 2) < .05f &&
                        std::abs(launchedAt.y - 5) < .001f &&
                        std::abs(launchedVelocity.x - 5) < .001f,
                    "initial velocity must move a gravity-off body at that speed from Play start");

            // A light body thrown at a resting heavy one barely moves it; swapped masses do.
            const auto targetSpeed = [](float throwerMass, float targetMass) {
                scene::Scene throwScene;
                scene::Collider body{scene::ColliderShape::Sphere, scene::ColliderMotion::Dynamic,
                                     true, true, 0};
                body.enableGravity = false;
                body.linearDamping = 0;
                body.massKg = throwerMass;
                body.initialVelocity = {10, 0, 0};
                (void)throwScene.create("thrower", {{0, 5, 0}, {1, 1, 1}}, false, {1, 1, 1, 1}, 1,
                                        0, body);
                body.massKg = targetMass;
                body.initialVelocity = {};
                const auto target = throwScene.create("target", {{3, 5, 0}, {1, 1, 1}}, false,
                                                      {1, 1, 1, 1}, 1, 0, body);
                physics::World world(throwScene.entities(), {{60, 0, 60}, 9.81f, 5});
                for (int tick = 0; tick < 60; ++tick)
                    world.step({}, false);
                return world.bodyVelocity(target)->x;
            };
            const float heavyTarget = targetSpeed(1, 1000);
            const float lightTarget = targetSpeed(1000, 1);
            require(lightTarget > 5 && heavyTarget > -.01f && heavyTarget < lightTarget * .05f,
                    "a light thrown body must transfer much less velocity to a heavy target");
        }
        {
            // Editor Play uses both loaded configs with scene-authored colliders.
            {
                std::ofstream file(fixture.path / "player.cfg");
                file << "version=1\nspeed=2\nsprint-speed=6\njump-speed=5\ngravity=9.81\n"
                        "sensitivity=0.005\ninvert-look=1\n";
            }
            scene::WeaponComponent previewWeapon;
            previewWeapon.weaponId = "preview";
            previewWeapon.displayName = "Preview";
            previewWeapon.damage = 40;
            previewWeapon.fireInterval = .2f;
            previewWeapon.magazine = 7;
            previewWeapon.reserve = 21;
            previewWeapon.reloadSeconds = .5f;
            scene::saveGameObjectBlueprint(fixture.path / "preview.fpsobj",
                                           {"Preview", {previewWeapon}});
            resources::ResourceManager previewResources(fixture.path);
            auto authored = scene::Scene::defaultArena();
            const auto loadedPlayer = gameplay::loadPlayerConfig(fixture.path);
            const auto loadedWeapon =
                scene::loadWeaponComponent(previewResources, "preview.fpsobj");
            gameplay::Player preview(authored.entities(), loadedPlayer, loadedWeapon);
            core::InputState in;
            in.setFocused(true);
            auto frame = preview.advance(in, 0);
            require(frame.weapon.magazine == 7 && frame.weapon.reserve == 21,
                    "scene preview must use loaded ammunition settings");
            in.setButton(core::InputButton::A, true);
            for (int tick = 0; tick < 30; ++tick) {
                in.beginFrame();
                frame = preview.advance(in, 1.0 / 60);
            }
            require(std::abs(frame.state.feet.x + 1) < .02f,
                    "scene preview must move at the loaded two-meter speed");
            // Fresh session fires at the center board with loaded sensitivity/inversion.
            gameplay::Player shooter(authored.entities(), loadedPlayer, loadedWeapon);
            in.setFocused(false);
            in.setFocused(true);
            in.addMouseMotion(0, 50.5f);
            frame = shooter.advance(in, 0);
            require(std::abs(frame.camera.pitch - .1325f) < 1e-5f,
                    "scene preview must apply loaded sensitivity and inversion");
            in.beginFrame();
            in.setButton(core::InputButton::MouseLeft, true);
            frame = shooter.advance(in, 1.0 / 60);
            require(frame.combat.hits == 1 && frame.weapon.magazine == 6,
                    "configured preview must fire once and consume one loaded round");
            require(std::count_if(frame.targets.begin(), frame.targets.end(),
                                  [](const gameplay::TargetState &target) {
                                      return target.health == 60;
                                  }) == 1,
                    "scene preview must apply loaded forty-point damage");
            in.beginFrame();
            in.setButton(core::InputButton::MouseLeft, false);
            in.setButton(core::InputButton::R, true);
            frame = shooter.advance(in, 1.0 / 60);
            require(frame.weapon.reloading, "configured preview reload must start");
            for (int tick = 0; tick < 32; ++tick) {
                in.beginFrame();
                frame = shooter.advance(in, 1.0 / 60);
            }
            require(!frame.weapon.reloading && frame.weapon.magazine == 7 &&
                        frame.weapon.reserve == 20,
                    "scene preview must finish the loaded half-second reload");
        }
        std::cout << "Actual Jolt floor/wall/gravity/jump, fixed-step equivalence, input/reset, "
                     "tuning, scene-authored colliders and hitscan/ammo/reload/health checks "
                     "passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
