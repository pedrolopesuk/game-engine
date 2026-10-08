#include "gameplay/fps/character-presentation.hpp"

#include "engine/resources/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 1e-4f) {
    return std::abs(a - b) <= tolerance;
}

float sum(const fps::gameplay::LocomotionWeights &w) {
    return w.idle + w.walk + w.jog + w.sprint;
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 2, "Usage: fps_character_tests <source-assets-root>");
        using namespace fps::gameplay;

        // Locomotion weights: idle at rest, pure clips at reference speeds, always sum to one.
        require(near(locomotionWeights(0).idle, 1), "standing still must be pure idle");
        require(near(locomotionWeights(1.6f).walk, 1), "walk speed must be pure walk");
        require(near(locomotionWeights(4).jog, 1), "jog speed must be pure jog");
        require(near(locomotionWeights(20).sprint, 1), "beyond sprint speed must be pure sprint");
        for (float speed : {-1.f, .4f, 2.5f, 5.f, 7.f, NAN})
            require(near(sum(locomotionWeights(speed)), 1), "locomotion weights must sum to one");
        const auto between = locomotionWeights(2.8f);
        require(between.walk > 0 && between.jog > 0 && between.idle == 0,
                "between walk and jog must cross-blend only those two clips");

        // Upper body: reload beats fire beats aim; fire pose expires.
        WeaponState weapon;
        require(upperBodyAction(weapon, -1) == UpperBodyAction::Aim, "idle weapon must aim");
        require(upperBodyAction(weapon, 0) == UpperBodyAction::Fire, "a fresh shot must fire");
        require(upperBodyAction(weapon, 1) == UpperBodyAction::Aim, "old shots must not hold fire");
        weapon.reloading = true;
        require(upperBodyAction(weapon, 0) == UpperBodyAction::Reload, "reload must win");

        // Reload clip rate stretches the authored clip over the configured reload.
        require(near(reloadPlaybackRate(3, 2), 1.5f), "3 s clip over 2 s reload plays at 1.5x");
        require(near(reloadPlaybackRate(0, 2), 1) && near(reloadPlaybackRate(3, 0), 1),
                "invalid durations must fall back to normal speed");

        // Aim math agrees with the player's hitscan direction convention.
        const auto forward = aimForward(0, 0);
        require(near(forward.x, 0) && near(forward.y, 0) && near(forward.z, -1),
                "yaw 0 pitch 0 must look down -Z");
        const auto model = fps::core::modelMatrix({}, {1, 1, 1}, aimEuler(.7f, .3f));
        const auto aim = aimForward(.7f, .3f);
        // Column 2 is the model +Z axis; a -Z-forward model points along -column2.
        require(near(-model.at(0, 2), aim.x) && near(-model.at(1, 2), aim.y) &&
                    near(-model.at(2, 2), aim.z),
                "aimEuler must rotate a -Z forward model onto aimForward");

        // Euler extraction round-trips core::modelMatrix's X-then-Y-then-Z convention.
        for (const auto angles : {fps::core::Vec3{.3f, -.8f, 1.1f},
                                  fps::core::Vec3{-1.2f, .4f, -.2f}, fps::core::Vec3{0, 3.0f, 0}}) {
            const auto matrix = fps::core::modelMatrix({}, {1, 1, 1}, angles);
            const auto rebuilt = fps::core::modelMatrix({}, {1, 1, 1}, eulerFromRotation(matrix));
            for (int row = 0; row < 3; ++row)
                for (int column = 0; column < 3; ++column)
                    require(near(matrix.at(row, column), rebuilt.at(row, column), 1e-4f),
                            "eulerFromRotation must rebuild the same rotation");
        }

        // Two-bone IK: reachable targets are hit exactly with bone lengths preserved and the
        // elbow bent toward the pole; unreachable targets clamp to full extension.
        {
            const fps::core::Vec3 shoulder{0, 1.4f, 0};
            fps::core::Vec3 reached;
            const auto elbow =
                solveTwoBoneElbow(shoulder, {.3f, 1.2f, -.35f}, {.2f, .5f, 0}, .3f, .28f, reached);
            const auto distance = [](fps::core::Vec3 a, fps::core::Vec3 b) {
                return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) +
                                 (a.z - b.z) * (a.z - b.z));
            };
            require(near(distance(reached, {.3f, 1.2f, -.35f}), 0, 1e-4f),
                    "reachable IK target must be reached");
            require(near(distance(shoulder, elbow), .3f, 1e-4f) &&
                        near(distance(elbow, reached), .28f, 1e-4f),
                    "IK must preserve bone lengths");
            require(elbow.y < 1.3f, "elbow must bend toward the downward pole");
            solveTwoBoneElbow(shoulder, {0, 1.4f, -2}, {0, 0, 0}, .3f, .28f, reached);
            require(near(distance(shoulder, reached), .58f, 1e-3f),
                    "unreachable IK target must clamp to full extension");
        }

        // Ammo readout.
        WeaponState ammo{24, 96};
        require(ammoText(ammo) == "24 / 96", "ammo text must read magazine / reserve");
        ammo.reloading = true;
        require(ammoText(ammo) == "RELOADING", "reload must be announced");
        require(ammoText(WeaponState{0, 0}) == "EMPTY", "no ammo anywhere reads EMPTY");

        // Full presentation on the real CC0 mannequin: body deforms, rifle sits near the right
        // hand in front of the camera, the head is hidden in first person, shots spawn effects.
        auto body = std::make_shared<fps::resources::Mesh>(
            fps::resources::loadMesh(argv[1], "third-party/quaternius-ual/mannequin.glb"));
        CharacterPresentation character(
            {body, "third-party/quaternius-ual/mannequin.glb",
             "third-party/quaternius-guns/AssaultRifle2_1.glb",
             "third-party/quaternius-guns/AssaultRifle2_1-palette.png"});
        CharacterView view;
        view.camera.position = {0, 1.6f, 0};
        view.camera.yaw = 0;
        view.camera.pitch = 0;
        view.feet = {0, 0, 0};
        view.weapon = {24, 96};
        auto frame = character.advance(view, 1.f / 60);
        require(frame.bodyVertices.size() == body->vertices.size(),
                "deformed body must keep every vertex");
        float top = -1e9f;
        for (const auto &vertex : frame.bodyVertices)
            top = std::max(top, vertex.position.y);
        require(top < 1.65f, "first-person body must hide the head (top below eye height)");
        const auto rifle = frame.rifle.transform.position;
        require(rifle.z < 0 && rifle.y > .9f && rifle.y < 1.8f,
                "rifle must sit in front of the eye at chest/shoulder height");
        require(frame.muzzle.z < rifle.z, "muzzle must be further forward than the grip");
        require(frame.effects.empty(), "no effects before the first shot");
        // Two-hand IK: the posed skin must reach both grip points (hands on the rifle).
        const auto nearestSkin = [&](fps::core::Vec3 point) {
            const float yawAngle = frame.body.transform.rotation.y;
            const float c = std::cos(yawAngle), s = std::sin(yawAngle);
            float best = 1e9f;
            for (const auto &vertex : frame.bodyVertices) {
                const auto &v = vertex.position;
                const fps::core::Vec3 world{frame.body.transform.position.x + c * v.x + s * v.z,
                                            frame.body.transform.position.y + v.y,
                                            frame.body.transform.position.z - s * v.x + c * v.z};
                const float dx = world.x - point.x, dy = world.y - point.y, dz = world.z - point.z;
                best = std::min(best, std::sqrt(dx * dx + dy * dy + dz * dz));
            }
            return best;
        };
        require(nearestSkin(frame.rightGrip) < .06f, "right hand must hold the pistol grip");
        require(nearestSkin(frame.leftGrip) < .06f, "left hand must hold the handguard");

        view.combat.shots = 1;
        view.combat.shotEnds.push_back({{0, 1.6f, -10}, true});
        frame = character.advance(view, 1.f / 60);
        require(frame.effects.size() == 3, "a hit shot spawns flash, tracer and impact");
        require(frame.camera.pitch > view.camera.pitch, "firing must kick the camera up");
        require(frame.action == UpperBodyAction::Fire, "a shot must play the fire pose");

        view.combat = {};
        for (int i = 0; i < 30; ++i)
            frame = character.advance(view, 1.f / 60);
        require(frame.effects.empty(), "effects must expire");
        require(near(frame.camera.pitch, view.camera.pitch, .01f), "recoil must recover");

        view.weapon.reloading = true;
        view.weapon.reloadRemaining = 1;
        frame = character.advance(view, 1.f / 60);
        require(frame.action == UpperBodyAction::Reload, "reloading must play the reload pose");

        view.firstPerson = false;
        frame = character.advance(view, 1.f / 60);
        top = -1e9f;
        for (const auto &vertex : frame.bodyVertices)
            top = std::max(top, vertex.position.y);
        require(top > 1.7f, "third-person body must show the head");

        std::cout << "character presentation ok\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
