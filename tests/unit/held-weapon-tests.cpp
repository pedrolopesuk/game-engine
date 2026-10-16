// Held weapons (ADR 0067): the character asset's socket attaches a weapon to a skeleton joint.
#include "engine/animation/animation-system.hpp"
#include "engine/animation/pose-math.hpp"
#include "engine/animation/rotation-frame.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/gameplay-assets.hpp"
#include "gameplay/fps/bot-squad.hpp"
#include "gameplay/fps/held-weapon.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string &message) {
    if (!condition)
        throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

bool near(fps::core::Vec3 a, fps::core::Vec3 b, float tolerance = 1e-3f) {
    return near(a.x, b.x, tolerance) && near(a.y, b.y, tolerance) && near(a.z, b.z, tolerance);
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

fps::core::Vec3 jointWorld(const fps::gameplay::HeldWeaponRig &rig,
                           const fps::animation::Pose &pose, fps::core::Vec3 feet, float bodyYaw) {
    const auto joints = fps::animation::poseJointMatrices(*rig.body, pose);
    const auto &joint = joints.at(rig.socketJoint);
    const auto rotated =
        fps::animation::rotationY(bodyYaw).apply({joint.at(0, 3), joint.at(1, 3), joint.at(2, 3)});
    return {feet.x + rotated.x, feet.y + rotated.y, feet.z + rotated.z};
}

} // namespace

int main(int argc, char **argv) {
    try {
        using namespace fps;
        using namespace fps::gameplay;
        if (argc < 2)
            throw std::runtime_error("usage: fps_held_weapon_tests <source-assets-root>");
        const std::filesystem::path assetRoot = argv[1];

        // --- Character asset v2: held weapon fields, migration from v1 -------------------------
        {
            const auto shipped =
                scene::parseCharacter(readFile(assetRoot / "characters" / "mannequin.fpschar"));
            require(shipped == scene::CharacterAsset{},
                    "the shipped character equals the defaults");
            const auto migrated = scene::parseCharacter("fps-character 1\nname \"Old\"\n");
            require(migrated.name == "Old" && migrated.heldWeapon.empty() &&
                        migrated.weaponSocket == "DEF-hand.R" &&
                        migrated.weaponSocketMode == scene::WeaponSocketMode::Aim &&
                        migrated.weaponSocketOffset == scene::Float3{0, 0, 0},
                    "a v1 character migrates with the held-weapon defaults");
            auto custom = scene::CharacterAsset{};
            custom.heldWeapon = "weapons/m4.fpsweapon";
            custom.weaponSocket = "DEF-hand.L";
            custom.weaponSocketMode = scene::WeaponSocketMode::Joint;
            custom.weaponSocketOffset = {.01f, .02f, .03f};
            custom.weaponSocketRotation = {10, -20, 30};
            const auto text = scene::serializeCharacter(custom);
            require(text.rfind("fps-character 2", 0) == 0 && scene::parseCharacter(text) == custom,
                    "a v2 character round-trips its socket fields");
            bool rejected = false;
            try {
                (void)scene::parseCharacter("fps-character 2\nheld-weapon \"x.png\"\n");
            } catch (const std::exception &) {
                rejected = true;
            }
            require(rejected, "held-weapon must name an .fpsweapon");
            rejected = false;
            try {
                (void)scene::parseCharacter("fps-character 2\nweapon-socket \"\"\n");
            } catch (const std::exception &) {
                rejected = true;
            }
            require(rejected, "weapon-socket must not be empty");
            const auto refs = scene::references(custom);
            bool lists = false;
            for (const auto &reference : refs)
                lists |= reference.first == "weapons/m4.fpsweapon";
            require(lists, "the held weapon is a tracked asset reference");
        }

        // --- Rig loading on the real mannequin ---------------------------------------------------
        resources::ResourceManager manager(assetRoot);
        const auto settings =
            scene::parseProjectSettings(readFile(assetRoot / "project.fpssettings"));
        std::vector<std::string> diagnostics;
        auto rig =
            loadHeldWeaponRig(manager, "characters/mannequin.fpschar", settings, diagnostics);
        require(rig && diagnostics.empty(), "the shipped character and weapon load as a rig");
        require(rig->body->skeleton.at(rig->socketJoint).name == "DEF-hand.R",
                "the socket resolves to the character's weapon-socket joint");
        {
            std::vector<std::string> notes;
            require(!loadHeldWeaponRig(manager, "characters/missing.fpschar", settings, notes) &&
                        !notes.empty(),
                    "a missing character asset is reported");
            notes.clear();
            scene::ProjectSettingsAsset badWeapon = settings;
            badWeapon.defaultWeapon = "weapons/does-not-exist.fpsweapon";
            require(!loadHeldWeaponRig(manager, "characters/mannequin.fpschar", badWeapon, notes) &&
                        !notes.empty(),
                    "a missing weapon asset is reported");
        }

        // --- Socket attachment transform ---------------------------------------------------------
        const auto &mesh = *rig->body;
        require(!mesh.animations.empty(), "the mannequin has clips");
        const auto idle = std::find_if(mesh.animations.begin(), mesh.animations.end(),
                                       [&](const auto &clip) { return clip.name == "Idle_Loop"; });
        require(idle != mesh.animations.end(), "Idle_Loop exists");
        const auto pose = animation::samplePose(mesh, *idle, .3f);
        const core::Vec3 feet{2, 0, -3};
        const float bodyYaw = .7f;
        const auto hand = jointWorld(*rig, pose, feet, bodyYaw);

        HeldWeaponInput input;
        input.feet = feet;
        input.bodyYaw = bodyYaw;
        input.aimYaw = 0;
        input.aimPitch = 0;
        const auto flat = placeHeldWeapon(*rig, pose, input, 4242);
        require(flat.entity.id == 4242 && flat.entity.name == "Held Weapon" &&
                    flat.entity.meshAsset == rig->weapon.mesh && flat.entity.mesh,
                "the weapon is a renderable entity with the weapon mesh");
        require(near(flat.socket, hand), "the socket is the joint's world position");
        // The weapon's grip socket sits on the joint: origin + R * grip == joint.
        {
            const auto rotation = animation::rotationY(0 + 3.14159265f);
            const auto grip = rotation.apply(
                {rig->weapon.gripSocket[0], rig->weapon.gripSocket[1], rig->weapon.gripSocket[2]});
            require(near(flat.entity.transform.position.x + grip.x, hand.x) &&
                        near(flat.entity.transform.position.y + grip.y, hand.y) &&
                        near(flat.entity.transform.position.z + grip.z, hand.z),
                    "the weapon's grip socket lies on the character's socket joint");
        }
        // Aim yaw 0 points the muzzle down -Z from the grip; the muzzle is ahead of the hand.
        const float reach = rig->weapon.muzzleSocket[2] - rig->weapon.gripSocket[2];
        require(near(flat.muzzle.z, hand.z - reach) &&
                    near(flat.muzzle.x, hand.x + 0,
                         2e-3f + std::abs(rig->weapon.muzzleSocket[0] - rig->weapon.gripSocket[0])),
                "the muzzle is ahead of the hand along the aim");
        input.aimYaw = 3.14159265f / 2; // turn left: forward is -X
        const auto left = placeHeldWeapon(*rig, pose, input, 1);
        require(left.muzzle.x < hand.x - reach * .9f && near(left.muzzle.z, hand.z, .1f),
                "aim yaw turns the weapon about the socket");
        input.aimYaw = 0;
        input.aimPitch = .5f;
        const auto up = placeHeldWeapon(*rig, pose, input, 1);
        require(up.muzzle.y > flat.muzzle.y + .2f && near(up.socket, flat.socket),
                "aim pitch raises the muzzle and leaves the socket on the joint");
        // The distance muzzle-to-grip is the weapon's own geometry, whatever the aim.
        require(near(std::sqrt((up.muzzle.x - hand.x) * (up.muzzle.x - hand.x) +
                               (up.muzzle.y - hand.y) * (up.muzzle.y - hand.y) +
                               (up.muzzle.z - hand.z) * (up.muzzle.z - hand.z)),
                     std::sqrt((flat.muzzle.x - hand.x) * (flat.muzzle.x - hand.x) +
                               (flat.muzzle.y - hand.y) * (flat.muzzle.y - hand.y) +
                               (flat.muzzle.z - hand.z) * (flat.muzzle.z - hand.z)),
                     2e-3f),
                "aiming rotates the weapon rigidly about its grip");

        // Socket offset (weapon axes) and rotation are data.
        {
            auto shifted = *rig;
            shifted.character.weaponSocketOffset = {0, .1f, 0};
            const auto moved =
                placeHeldWeapon(shifted, pose, HeldWeaponInput{feet, bodyYaw, 0, 0}, 1);
            // Aim yaw 0, pitch 0: weapon +Y is world +Y, so the weapon sits .1 m higher.
            require(
                near(moved.entity.transform.position.y, flat.entity.transform.position.y + .1f) &&
                    near(moved.socket, flat.socket),
                "the socket offset moves the weapon in its own axes, not the joint");
            auto turned = *rig;
            turned.character.weaponSocketRotation = {0, 90, 0};
            const auto rolled =
                placeHeldWeapon(turned, pose, HeldWeaponInput{feet, bodyYaw, 0, 0}, 1);
            require(near(rolled.muzzle.x, hand.x - reach, 2e-2f) ||
                        near(rolled.muzzle.x, hand.x + reach, 2e-2f),
                    "the socket rotation turns the weapon about its grip");
            auto jointMode = *rig;
            jointMode.character.weaponSocketMode = scene::WeaponSocketMode::Joint;
            const auto following =
                placeHeldWeapon(jointMode, pose, HeldWeaponInput{feet, bodyYaw, 0, 0}, 1);
            require(near(following.socket, flat.socket) &&
                        !near(following.muzzle, flat.muzzle, 1e-3f),
                    "joint mode orients the weapon by the joint, not the aim");
            // The weapon follows the body: a later animation time moves the hand and the weapon.
            const auto later = animation::samplePose(mesh, *idle, 1.1f);
            const auto movedPose =
                placeHeldWeapon(*rig, later, HeldWeaponInput{feet, bodyYaw, 0, 0}, 1);
            require(near(movedPose.socket, jointWorld(*rig, later, feet, bodyYaw)),
                    "the weapon follows the animated joint");
        }

        // --- Set: ids, visibility, muzzle lookup
        // ---------------------------------------------------
        {
            animation::AnimationSystem animationSystem;
            auto shared = std::shared_ptr<const resources::Mesh>(rig->body);
            animationSystem.play(11, shared, {"Idle_Loop", 1, true});
            animationSystem.play(12, shared, {"Idle_Loop", 1, true});
            animationSystem.advance(.25);
            const auto state = animationSystem.pose(11);
            require(state && state->size() == mesh.skeleton.size(),
                    "the animation system exposes the pose it deforms with");
            require(!animationSystem.pose(99), "an unknown entity has no pose");
            HeldWeaponSet set;
            require(!set.active() && set.place({}, animationSystem).empty(), "no rig, no weapons");
            set.setRig(rig, 5000);
            std::vector<HeldWeaponOwner> owners{{11, {{0, 0, 0}, 0, 0, 0}, true},
                                                {12, {{3, 0, 0}, 0, 0, 0}, false},
                                                {99, {{6, 0, 0}, 0, 0, 0}, true}};
            const auto placed = set.place(owners, animationSystem);
            require(placed.size() == 1 && placed[0].id == 5000,
                    "visible owners with a pose get a weapon, ids count from the first id");
            require(set.muzzle(11) && !set.muzzle(12) && !set.muzzle(99),
                    "only placed weapons report a muzzle");
            set.setRig(std::nullopt, 0);
            require(!set.active() && !set.muzzle(11), "clearing the rig clears the weapons");
        }

        // --- Bot clip and yaw helpers
        // --------------------------------------------------------------
        {
            BotClips clips;
            clips.idle = "Idle";
            clips.walk = "Walk";
            clips.aim = "Aim";
            BotSquadPose posed;
            require(botClipFor(clips, posed) == "Idle", "a bot stands in Idle");
            posed.aiming = true;
            require(botClipFor(clips, posed) == "Aim", "an engaging bot standing still aims");
            posed.moving = true;
            require(botClipFor(clips, posed) == "Walk", "a moving bot walks");
            posed.moving = false;
            clips.aim.clear();
            require(botClipFor(clips, posed) == "Idle", "no aim clip falls back to Idle");
            posed.yaw = 0;
            require(near(botMeshYaw(posed), 3.14159265f),
                    "the mesh faces forward (+Z rest) at yaw+pi");
        }
        std::cout << "held weapon tests passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
