#include "gameplay/fps/character-presentation.hpp"

#include "engine/resources/mesh.hpp"
#include "engine/resources/resource-manager.hpp"
#include "engine/scene/gameplay-assets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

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

// Deterministic scenario replay used to pin the presentation against recorded values.
struct Sample {
    float values[16];
};
std::vector<Sample> replayScenarios(fps::gameplay::CharacterPresentation &character) {
    using namespace fps::gameplay;
    std::vector<Sample> samples;
    const auto record = [&](const CharacterFrame &frame) {
        double checksum = 0;
        for (const auto &vertex : frame.bodyVertices)
            checksum += std::abs(vertex.position.x) + std::abs(vertex.position.y) +
                        std::abs(vertex.position.z);
        Sample s{{frame.rifle.transform.position.x, frame.rifle.transform.position.y,
                  frame.rifle.transform.position.z, frame.muzzle.x, frame.muzzle.y, frame.muzzle.z,
                  frame.rightGrip.x, frame.rightGrip.y, frame.rightGrip.z, frame.leftGrip.x,
                  frame.leftGrip.y, frame.leftGrip.z, frame.camera.pitch,
                  std::sin(frame.rifle.transform.rotation.z), frame.body.transform.rotation.y,
                  static_cast<float>(checksum)}};
        samples.push_back(s);
    };
    const float dt = 1.f / 60;
    CharacterView view;
    view.camera.position = {1, 1.6f, -2};
    view.camera.yaw = .3f;
    view.camera.pitch = -.1f;
    view.feet = {1, 0, -2};
    view.weapon = {24, 96};
    view.reloadSeconds = 2;
    record(character.advance(view, dt)); // 0 idle
    view.velocity = {3, 0, 0};
    CharacterFrame frame;
    for (int i = 0; i < 37; ++i)
        frame = character.advance(view, dt);
    record(frame); // 1 walking bob
    view.velocity = {0, 0, -7};
    for (int i = 0; i < 60; ++i)
        frame = character.advance(view, dt);
    record(frame); // 2 sprint pose
    view.velocity = {};
    for (int i = 0; i < 90; ++i)
        frame = character.advance(view, dt);
    record(frame); // 3 back to idle
    view.combat.shots = 1;
    frame = character.advance(view, dt);
    record(frame); // 4 first shot frame
    view.combat = {};
    for (int i = 0; i < 3; ++i)
        frame = character.advance(view, dt);
    record(frame); // 5 recoil spring
    view.combat.shots = 2;
    frame = character.advance(view, dt);
    view.combat = {};
    for (int i = 0; i < 40; ++i)
        frame = character.advance(view, dt);
    record(frame); // 6 recovered
    view.weapon.reloading = true;
    for (const float remaining : {1.9f, 1.5f, 1.0f, .6f, .2f}) {
        view.weapon.reloadRemaining = remaining;
        frame = character.advance(view, dt);
        record(frame); // 7..11 reload progress .05 .25 .5 .7 .9
    }
    view.weapon.reloading = false;
    view.grounded = false;
    for (int i = 0; i < 20; ++i)
        frame = character.advance(view, dt);
    record(frame); // 12 airborne
    view.grounded = true;
    frame = character.advance(view, dt);
    record(frame); // 13 landing dip
    view.firstPerson = false;
    view.velocity = {2, 0, 0};
    for (int i = 0; i < 10; ++i)
        frame = character.advance(view, dt);
    record(frame); // 14 third person
    return samples;
}

// Values recorded from the hardcoded implementation (before ADR 0052): rifle position, muzzle,
// right grip, left grip, camera pitch, sin(rifle roll), body yaw and a body-vertex checksum.
// The asset-driven presentation must reproduce them (reload samples within the Catmull-Rom
// approximation of the old sine tilt, about half a millimetre).
constexpr float golden[15][16] = {
    {0.952640f, 1.410853f, -2.491488f, 0.823960f, 1.443594f, -2.907475f, 1.002042f, 1.397457f,
     -2.331785f, 0.901768f, 1.423751f, -2.655944f, -0.100000f, -0.000000f, 2.991593f,
     69407.773438f},
    {0.950337f, 1.404575f, -2.490117f, 0.822654f, 1.438800f, -2.906291f, 0.999356f, 1.390609f,
     -2.330344f, 0.899859f, 1.418060f, -2.654647f, -0.100000f, -0.000245f, 2.991593f,
     68855.953125f},
    {0.912012f, 1.358694f, -2.441882f, 0.602543f, 1.264998f, -2.735355f, 1.030825f, 1.393906f,
     -2.328885f, 0.789667f, 1.321610f, -2.557885f, -0.100000f, 0.368903f, 2.991593f, 68664.875000f},
    {0.952702f, 1.408750f, -2.491287f, 0.823990f, 1.440018f, -2.907377f, 1.002117f, 1.395919f,
     -2.331542f, 0.901818f, 1.421066f, -2.655783f, -0.100000f, -0.000000f, 2.991593f,
     69306.890625f},
    {0.953902f, 1.412185f, -2.487409f, 0.825339f, 1.449816f, -2.903018f, 1.003256f, 1.396912f,
     -2.327860f, 0.903076f, 1.427016f, -2.651716f, -0.094000f, -0.000000f, 2.991593f,
     69326.945312f},
    {0.955504f, 1.409878f, -2.482229f, 0.826956f, 1.448069f, -2.897792f, 1.004853f, 1.394390f,
     -2.322698f, 0.904684f, 1.424931f, -2.646517f, -0.100000f, -0.000000f, 2.991593f,
     69148.351562f},
    {0.952621f, 1.411562f, -2.491550f, 0.823952f, 1.444804f, -2.907501f, 1.002018f, 1.397974f,
     -2.331862f, 0.901753f, 1.424658f, -2.655992f, -0.100000f, -0.000000f, 2.991593f,
     69516.265625f},
    {0.952780f, 1.406181f, -2.491036f, 0.821176f, 1.422230f, -2.907087f, 1.003258f, 1.399195f,
     -2.331260f, 0.905867f, 1.400523f, -2.636662f, -0.100000f, 0.075078f, 2.991593f, 68398.289062f},
    {0.953346f, 1.387069f, -2.489205f, 0.812460f, 1.339600f, -2.899783f, 1.007239f, 1.404521f,
     -2.331357f, 0.931294f, 1.286810f, -2.449685f, -0.100000f, 0.321670f, 2.991593f, 62785.832031f},
    {0.953646f, 1.376934f, -2.488235f, 0.808819f, 1.294362f, -2.891822f, 1.008984f, 1.407915f,
     -2.332983f, 0.818363f, 0.936140f, -2.368630f, -0.100000f, 0.431154f, 2.991593f, 57494.671875f},
    {0.953447f, 1.383650f, -2.488879f, 0.811089f, 1.324116f, -2.897372f, 1.007880f, 1.405750f,
     -2.331801f, 0.917334f, 1.249619f, -2.438195f, -0.100000f, 0.361880f, 2.991593f, 62176.710938f},
    {0.952929f, 1.401126f, -2.490555f, 0.818566f, 1.400159f, -2.906033f, 1.004422f, 1.400681f,
     -2.330952f, 0.915519f, 1.363111f, -2.588853f, -0.100000f, 0.147128f, 2.991593f, 66784.601562f},
    {0.952579f, 1.412911f, -2.491686f, 0.823932f, 1.447093f, -2.907567f, 1.001968f, 1.398961f,
     -2.332026f, 0.901720f, 1.426379f, -2.656100f, -0.100000f, -0.000000f, 2.991593f,
     68342.812500f},
    {0.953404f, 1.385087f, -2.489018f, 0.824757f, 1.419294f, -2.904898f, 1.002792f, 1.371127f,
     -2.329360f, 0.902545f, 1.398564f, -2.653432f, -0.100000f, -0.000000f, 2.991593f,
     67639.687500f},
    {0.849109f, 1.363000f, -2.649091f, 0.718898f, 1.397387f, -3.064469f, 1.006945f, 1.388063f,
     -2.332437f, 0.905479f, 1.415640f, -2.656118f, -0.100000f, 0.000400f, 3.441593f,
     71593.468750f}};

void comparePrevious(const std::vector<Sample> &samples, const char *context) {
    require(samples.size() == 15, "scenario replay must produce every recorded sample");
    for (std::size_t i = 0; i < samples.size(); ++i)
        for (std::size_t j = 0; j < 16; ++j) {
            const float tolerance = j == 15   ? 1e-3f * std::max(1.f, std::abs(golden[i][j]))
                                    : j == 13 ? 8e-3f
                                              : 3e-3f;
            require(near(samples[i].values[j], golden[i][j], tolerance),
                    std::string(context) + ": scenario " + std::to_string(i) + " value " +
                        std::to_string(j) + " differs from the previous hardcoded behaviour (" +
                        std::to_string(samples[i].values[j]) + " vs " +
                        std::to_string(golden[i][j]) + ")");
        }
}

template <typename Function> void rejects(Function function, const char *fragment) {
    try {
        function();
    } catch (const std::exception &error) {
        if (std::string(error.what()).find(fragment) != std::string::npos)
            return;
        throw std::runtime_error(std::string("wrong rejection diagnostic for '") + fragment +
                                 "': " + error.what());
    }
    throw std::runtime_error(std::string("invalid data was accepted: ") + fragment);
}

std::string readFile(const std::filesystem::path &path) {
    return fps::scene::readTextAsset(path);
}

// ADR 0052 formats: the shipped assets equal the engine defaults, round-trip, and bad data is
// rejected with a diagnostic naming the problem.
void assetFormats(const std::filesystem::path &assets) {
    using namespace fps::scene;
    const auto characterText = readFile(assets / "characters/mannequin.fpschar");
    const auto weaponText = readFile(assets / "weapons/m4.fpsweapon");
    const auto character = parseCharacter(characterText);
    const auto weapon = parseWeaponPresentation(weaponText);
    require(character == CharacterAsset{},
            "shipped mannequin.fpschar must equal the engine default character");
    require(weapon == WeaponPresentationAsset{},
            "shipped m4.fpsweapon must equal the engine default weapon");
    require(parseCharacter(serializeCharacter(character)) == character,
            "character round-trips through the text format");
    require(parseWeaponPresentation(serializeWeaponPresentation(weapon)) == weapon,
            "weapon round-trips through the text format");
    // The serialized form is stable (a second round trip is byte-identical).
    require(serializeCharacter(parseCharacter(serializeCharacter(character))) ==
                serializeCharacter(character),
            "character serialization is stable");
    require(serializeWeaponPresentation(parseWeaponPresentation(
                serializeWeaponPresentation(weapon))) == serializeWeaponPresentation(weapon),
            "weapon serialization is stable");

    // A customized asset keeps every edited value.
    CharacterAsset custom = character;
    custom.name = "Soldier";
    custom.hiddenJoints = {"DEF-head"};
    custom.cameraOffset = {.05f, -.02f, .03f};
    custom.walkSpeed = 2;
    custom.rightElbowPole = {.1f, .2f, -.3f};
    require(parseCharacter(serializeCharacter(custom)) == custom, "custom character round-trips");
    WeaponPresentationAsset heavy = weapon;
    heavy.name = "LMG";
    heavy.holdOffset = {.6f, .12f, -.2f};
    heavy.recoilKick = {8, 11};
    heavy.reload = {{0, ReloadHandTarget::Handguard, 0},
                    {.4f, ReloadHandTarget::Pouch, .5f},
                    {1, ReloadHandTarget::Handguard, 0}};
    require(parseWeaponPresentation(serializeWeaponPresentation(heavy)) == heavy,
            "custom weapon round-trips");
    require(references(character).size() == 2 && references(weapon).size() == 2,
            "assets report their mesh and texture references");

    // Version/signature and field rejection.
    rejects([&] { (void)parseCharacter("fps-weapon 1\n"); }, "expected fps-character header");
    rejects([&] { (void)parseCharacter("fps-character 3\n"); }, "unsupported version 3");
    rejects([&] { (void)parseWeaponPresentation("fps-character 1\n"); },
            "expected fps-weapon header");
    rejects([&] { (void)parseCharacter("fps-character 1\nbogus 1\n"); }, "unknown field 'bogus'");
    rejects([&] { (void)parseCharacter("fps-character 1\nname \"A\"\nname \"B\"\n"); },
            "duplicate field 'name'");
    rejects([&] { (void)parseCharacter("fps-character 1\nwalk-speed fast\n"); },
            "malformed 'walk-speed'");
    rejects([&] { (void)parseCharacter("fps-character 1\ncamera-offset 1 2\n"); },
            "malformed 'camera-offset'");
    rejects([&] { (void)parseCharacter("fps-character 1\ncamera-offset 1 2 3 4\n"); },
            "unexpected trailing data");
    rejects([&] { (void)parseCharacter("fps-character 1\ncamera-offset 1 2 9\n"); },
            "camera-offset");
    rejects([&] { (void)parseCharacter("fps-character 1\nwalk-speed 5\njog-speed 4\n"); },
            "walk < jog < sprint");
    rejects([&] { (void)parseCharacter("fps-character 1\nbody-mesh \"../x.glb\"\n"); },
            "body-mesh");
    rejects([&] { (void)parseCharacter("fps-character 1\nidle-clip \"\"\n"); },
            "idle-clip: must not be empty");
    rejects([&] { (void)parseCharacter("fps-character 1\nbody-tint 2 0 0 1\n"); }, "body-tint");
    rejects([&] { (void)parseWeaponPresentation("fps-weapon 1\nhold-offset 9 0 0\n"); },
            "hold-offset");
    rejects([&] { (void)parseWeaponPresentation("fps-weapon 1\nrecoil-kick 5 1\n"); },
            "recoil-kick");
    rejects([&] { (void)parseWeaponPresentation("fps-weapon 1\nmesh \"a.png\"\n"); }, "mesh");
    rejects([&] { (void)parseWeaponPresentation("fps-weapon 1\nkeyframe\ntime 0\n"); },
            "missing endkeyframe");
    rejects([&] { (void)parseWeaponPresentation("fps-weapon 1\nendkeyframe\n"); },
            "endkeyframe without keyframe");
    rejects([&] { (void)parseWeaponPresentation("fps-weapon 1\nkeyframe\nkeyframe\n"); },
            "nested keyframe");
    rejects(
        [&] {
            (void)parseWeaponPresentation("fps-weapon 1\nkeyframe\ntarget hand\nendkeyframe\n");
        },
        "unknown 'target'");
    rejects(
        [&] {
            (void)parseWeaponPresentation("fps-weapon 1\nkeyframe\ntime 0\nendkeyframe\nkeyframe\n"
                                          "time 0.5\nendkeyframe\n");
        },
        "last at time 1");
    rejects(
        [&] {
            (void)parseWeaponPresentation(
                "fps-weapon 1\nkeyframe\ntime 0\nendkeyframe\nkeyframe\ntime 0.7\nendkeyframe\n"
                "keyframe\ntime 0.5\nendkeyframe\nkeyframe\ntime 1\nendkeyframe\n");
        },
        "strictly increasing");
    rejects([&] { (void)parseWeaponPresentation("fps-weapon 1\nkeyframe\ntime 0\nendkeyframe\n"); },
            "2 to 16 keyframes");
    auto broken = custom;
    broken.jogSpeed = 1;
    rejects([&] { (void)serializeCharacter(broken); }, "cannot save fps-character");
    auto brokenWeapon = weapon;
    brokenWeapon.reload.pop_back();
    rejects([&] { (void)serializeWeaponPresentation(brokenWeapon); }, "cannot save fps-weapon");

    // Project settings choose the default character and weapon.
    ProjectSettingsAsset settings;
    settings.defaultCharacter = "characters/mannequin.fpschar";
    settings.defaultWeapon = "weapons/m4.fpsweapon";
    require(parseProjectSettings(serializeProjectSettings(settings)) == settings,
            "project settings keep the default character and weapon");
    rejects(
        [] { (void)parseProjectSettings("fps-project-settings 1\ndefault-weapon \"a.fpsfx\"\n"); },
        "default-weapon");
    const auto shipped = parseProjectSettings(readFile(assets / "project.fpssettings"));
    require(shipped.defaultCharacter == "characters/mannequin.fpschar" &&
                shipped.defaultWeapon == "weapons/m4.fpsweapon",
            "the shipped project names the mannequin and the M4");
}

} // namespace

int main(int argc, char **argv) {
    try {
        require(argc >= 2, "Usage: fps_character_tests <source-assets-root>");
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
        // hand in front of the camera, the head is hidden in first person.
        const std::filesystem::path assetRoot = argv[1];
        assetFormats(assetRoot);

        // The runtime reads the project's Character/Weapon assets through the resource manager.
        fps::resources::ResourceManager manager(assetRoot);
        std::vector<std::string> diagnostics;
        const auto settings =
            fps::scene::parseProjectSettings(readFile(assetRoot / "project.fpssettings"));
        auto loaded = loadPlayerCharacter(manager, settings, diagnostics);
        require(loaded && diagnostics.empty(), "the shipped character and weapon must load");
        const auto body = loaded->body;
        require(loaded->character == fps::scene::CharacterAsset{} &&
                    loaded->weapon == fps::scene::WeaponPresentationAsset{},
                "loaded assets equal the shipped values");
        // A project naming no assets uses the same defaults; a bad file falls back with a note.
        {
            std::vector<std::string> notes;
            auto defaults = loadPlayerCharacter(manager, {}, notes);
            require(defaults && notes.empty() && defaults->weapon == loaded->weapon,
                    "empty project settings use the engine defaults");
            fps::scene::ProjectSettingsAsset missing;
            missing.defaultWeapon = "weapons/does-not-exist.fpsweapon";
            auto fallback = loadPlayerCharacter(manager, missing, notes);
            require(fallback && notes.size() == 1 &&
                        notes[0].find("engine defaults used") != std::string::npos,
                    "a missing named asset falls back to defaults with a diagnostic");
            fps::scene::ProjectSettingsAsset noBody;
            noBody.defaultCharacter = "characters/mannequin.fpschar";
            std::vector<std::string> failures;
            fps::resources::ResourceManager empty(std::filesystem::temp_directory_path());
            require(!loadPlayerCharacter(empty, noBody, failures) && !failures.empty(),
                    "unavailable meshes report a diagnostic and no character");
        }

        // The asset-driven presentation reproduces the previous hardcoded behaviour.
        if (argc == 3) {
            CharacterPresentation dumped(*loaded);
            for (const auto &sample : replayScenarios(dumped)) {
                std::cout << "    {";
                for (int i = 0; i < 16; ++i)
                    std::printf("%.6ff%s", sample.values[i], i == 15 ? "" : ", ");
                std::cout << "},\n";
            }
        }
        {
            CharacterPresentation previous(*loaded);
            comparePrevious(replayScenarios(previous), "shipped assets");
            CharacterAssets defaulted;
            defaulted.body = body;
            CharacterPresentation fromDefaults(defaulted);
            comparePrevious(replayScenarios(fromDefaults), "engine defaults");
        }
        CharacterPresentation character(*loaded);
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
        require(frame.camera.pitch > view.camera.pitch, "firing must kick the camera up");
        require(frame.action == UpperBodyAction::Fire, "a shot must play the fire pose");

        view.combat = {};
        for (int i = 0; i < 30; ++i)
            frame = character.advance(view, 1.f / 60);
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

        // Behaviour follows the assets: every tuning value is data, not C++.
        {
            CharacterView resting;
            resting.camera.position = {0, 1.6f, 0};
            resting.camera.yaw = 0;
            resting.camera.pitch = 0;
            resting.feet = {0, 0, 0};
            resting.weapon = {24, 96};
            const auto step = [&](const CharacterAssets &assets, CharacterView state,
                                  int frames = 1) {
                CharacterPresentation presentation(assets);
                CharacterFrame result;
                for (int i = 0; i < frames; ++i)
                    result = presentation.advance(state, 1.f / 60);
                return result;
            };
            CharacterAssets base = *loaded;
            const auto reference = step(base, resting);

            auto moved = base;
            moved.weapon.holdOffset = {.6f, .10f, -.14f};
            require(near(step(moved, resting).rifle.transform.position.z,
                         reference.rifle.transform.position.z - .1f, 1e-3f),
                    "the weapon's hold offset places the rifle");

            auto eye = base;
            eye.character.cameraOffset = {0, 0, .05f};
            require(near(step(eye, resting).camera.position.y, 1.65f, 1e-4f),
                    "the character's eye offset moves the camera");

            auto seen = base;
            seen.character.hiddenJoints.clear();
            float topVisible = -1e9f;
            for (const auto &vertex : step(seen, resting).bodyVertices)
                topVisible = std::max(topVisible, vertex.position.y);
            require(topVisible > 1.7f, "an empty hidden-joint list keeps the head visible");

            auto sockets = base;
            sockets.weapon.muzzleSocket = {0, .076f, .6f};
            require(near(step(sockets, resting).muzzle.z, reference.muzzle.z - .17f, 2e-3f),
                    "the weapon's muzzle socket places the muzzle");
            require(reference.ejection.z > reference.muzzle.z &&
                        reference.ejection.x != reference.muzzle.x,
                    "the ejection port sits behind the muzzle on the receiver");

            auto missingClip = base;
            missingClip.character.idleClip = "No_Such_Clip";
            rejects([&] { (void)step(missingClip, resting); }, "missing animation clip");
            auto missingJoint = base;
            missingJoint.character.rightHand = "no-such-joint";
            rejects([&] { (void)step(missingJoint, resting); }, "missing joint");
            auto invalid = base;
            invalid.character.walkSpeed = 9;
            rejects([&] { (void)step(invalid, resting); }, "character asset invalid");

            auto kicker = base;
            kicker.weapon.cameraKick = {.03f, .03f};
            CharacterView firing = resting;
            firing.combat.shots = 1;
            require(near(step(kicker, firing).camera.pitch, .03f - .3f / 60, 1e-4f),
                    "the weapon's camera kick per shot sets the camera pitch");
            auto ranged = base;
            ranged.weapon.cameraKick = {.01f, .05f};
            const auto firstKick = step(ranged, firing).camera.pitch;
            require(firstKick >= .01f - .3f / 60 && firstKick <= .05f &&
                        near(step(ranged, firing).camera.pitch, firstKick, 1e-6f),
                    "ranged kicks stay inside the range and are deterministic");

            CharacterView reloading = resting;
            reloading.weapon.reloading = true;
            reloading.weapon.reloadRemaining = 1.9f;
            const auto defaultReload = step(base, reloading);
            auto pouchOnly = base;
            pouchOnly.weapon.reload = {{0, fps::scene::ReloadHandTarget::Pouch, 0},
                                       {1, fps::scene::ReloadHandTarget::Pouch, 0}};
            require(step(pouchOnly, reloading).leftGrip.y < defaultReload.leftGrip.y - .2f,
                    "reload keyframes choose where the off hand goes");

            auto stance = base;
            stance.character.thirdPersonBodyForward = .5f;
            CharacterView outside = resting;
            outside.firstPerson = false;
            require(near(step(stance, outside).body.transform.position.z, -.5f, 1e-4f),
                    "third-person settings come from the character asset");
        }

        std::cout << "character presentation ok\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
