#include "gameplay/fps/character-presentation.hpp"

#include "engine/resources/mesh.hpp"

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
             "third-party/kenney-blaster-kit/models/blaster-k.glb",
             "third-party/kenney-blaster-kit/models/Textures/colormap.png"});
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
