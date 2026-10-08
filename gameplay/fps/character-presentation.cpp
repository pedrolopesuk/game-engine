#include "gameplay/fps/character-presentation.hpp"

#include "engine/resources/resource-manager.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace fps::gameplay {
namespace {

constexpr float pi = 3.14159265f;

// Locomotion reference speeds (m/s) at which each clip plays at full weight.
constexpr float walkSpeed = 1.6f;
constexpr float jogSpeed = 4.0f;
constexpr float sprintSpeed = 7.5f;

constexpr float fireHoldSeconds = .18f;
constexpr float airFadeRate = 10;

// First-person rifle pose in camera space (forward, right, up), metres: lower right like the UE
// template. Procedural motion (breathing, bob, recoil, sprint, reload) is layered on top and both
// hands are placed on the rifle with two-bone IK, so the hold no longer depends on the clips.
constexpr float viewForward = .50f;
constexpr float viewRight = .10f;
constexpr float viewUp = -.14f;
// Body placement in first person: slightly ahead of the feet and turned into a shooting stance
// (left shoulder forward) so both arms can reach the rifle.
constexpr float bodyForward = .10f;
constexpr float stanceTwist = -.45f;
// Wrist sits this far behind the palm socket along the knuckle direction.
constexpr float palmToWrist = .075f;

// Shot effects lifetimes (seconds).
constexpr float flashSeconds = .05f;
constexpr float tracerSeconds = .06f;
constexpr float impactSeconds = .18f;

float clamp01(float value) {
    return std::clamp(value, 0.f, 1.f);
}

float approach(float value, float target, float rate, float seconds) {
    const float step = rate * seconds;
    return value < target ? std::min(target, value + step) : std::max(target, value - step);
}

float smooth(float t) {
    t = clamp01(t);
    return t * t * (3 - 2 * t);
}

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
core::Vec3 sub(core::Vec3 a, core::Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
core::Vec3 scaled(core::Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}
float dot(core::Vec3 a, core::Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
core::Vec3 cross(core::Vec3 a, core::Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float length(core::Vec3 v) {
    return std::sqrt(dot(v, v));
}
core::Vec3 normalized(core::Vec3 v, core::Vec3 fallback = {0, 0, 1}) {
    const float l = length(v);
    return l > 1e-8f ? scaled(v, 1 / l) : fallback;
}
core::Vec3 lerp(core::Vec3 a, core::Vec3 b, float t) {
    return add(a, scaled(sub(b, a), t));
}

// 3x3 rotation, column-major columns c[0..2].
struct Rot {
    std::array<core::Vec3, 3> c{core::Vec3{1, 0, 0}, core::Vec3{0, 1, 0}, core::Vec3{0, 0, 1}};
    core::Vec3 apply(core::Vec3 v) const {
        return add(add(scaled(c[0], v.x), scaled(c[1], v.y)), scaled(c[2], v.z));
    }
    Rot transposed() const {
        Rot r;
        r.c[0] = {c[0].x, c[1].x, c[2].x};
        r.c[1] = {c[0].y, c[1].y, c[2].y};
        r.c[2] = {c[0].z, c[1].z, c[2].z};
        return r;
    }
};
Rot operator*(const Rot &a, const Rot &b) {
    Rot r;
    for (int i = 0; i < 3; ++i)
        r.c[i] = a.apply(b.c[i]);
    return r;
}
Rot rotX(float a) {
    Rot r;
    r.c[1] = {0, std::cos(a), std::sin(a)};
    r.c[2] = {0, -std::sin(a), std::cos(a)};
    return r;
}
Rot rotY(float a) {
    Rot r;
    r.c[0] = {std::cos(a), 0, -std::sin(a)};
    r.c[2] = {std::sin(a), 0, std::cos(a)};
    return r;
}
Rot rotZ(float a) {
    Rot r;
    r.c[0] = {std::cos(a), std::sin(a), 0};
    r.c[1] = {-std::sin(a), std::cos(a), 0};
    return r;
}
Rot fromQuat(const std::array<float, 4> &q) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    Rot r;
    r.c[0] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
    r.c[1] = {2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)};
    r.c[2] = {2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
    return r;
}
std::array<float, 4> toQuat(const Rot &r) {
    const float m00 = r.c[0].x, m11 = r.c[1].y, m22 = r.c[2].z;
    const float m01 = r.c[1].x, m10 = r.c[0].y, m02 = r.c[2].x, m20 = r.c[0].z;
    const float m12 = r.c[2].y, m21 = r.c[1].z;
    std::array<float, 4> q{};
    const float trace = m00 + m11 + m22;
    if (trace > 0) {
        const float s = std::sqrt(trace + 1) * 2;
        q = {(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, .25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1 + m00 - m11 - m22) * 2;
        q = {.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const float s = std::sqrt(1 + m11 - m00 - m22) * 2;
        q = {(m01 + m10) / s, .25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const float s = std::sqrt(1 + m22 - m00 - m11) * 2;
        q = {(m02 + m20) / s, (m12 + m21) / s, .25f * s, (m10 - m01) / s};
    }
    const float n = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (auto &v : q)
        v /= n;
    return q;
}
// Smallest rotation taking unit direction a onto unit direction b.
Rot fromTo(core::Vec3 a, core::Vec3 b) {
    a = normalized(a);
    b = normalized(b);
    const auto axis = cross(a, b);
    const float s = length(axis);
    const float c = dot(a, b);
    if (s < 1e-6f) {
        if (c > 0)
            return {};
        // 180 degrees: any perpendicular axis.
        const auto perpendicular =
            normalized(std::abs(a.x) < .9f ? cross(a, {1, 0, 0}) : cross(a, {0, 1, 0}));
        const auto k = perpendicular;
        Rot r;
        r.c[0] = sub(scaled(k, 2 * k.x), {1, 0, 0});
        r.c[1] = sub(scaled(k, 2 * k.y), {0, 1, 0});
        r.c[2] = sub(scaled(k, 2 * k.z), {0, 0, 1});
        return r;
    }
    const auto k = scaled(axis, 1 / s);
    const float t = 1 - c;
    Rot r;
    r.c[0] = {t * k.x * k.x + c, t * k.x * k.y + s * k.z, t * k.x * k.z - s * k.y};
    r.c[1] = {t * k.x * k.y - s * k.z, t * k.y * k.y + c, t * k.y * k.z + s * k.x};
    r.c[2] = {t * k.x * k.z + s * k.y, t * k.y * k.z - s * k.x, t * k.z * k.z + c};
    return r;
}
// Rotation taking frame (a1, a2) onto frame (b1, b2): a1 -> b1 exactly, a2 as close as possible.
Rot alignFrames(core::Vec3 a1, core::Vec3 a2, core::Vec3 b1, core::Vec3 b2) {
    const auto frame = [](core::Vec3 x, core::Vec3 hint) {
        x = normalized(x);
        const auto z = normalized(cross(x, hint), normalized(cross(x, {0, 1, 0})));
        const auto y = cross(z, x);
        Rot r;
        r.c = {x, y, z};
        return r;
    };
    return frame(b1, b2) * frame(a1, a2).transposed();
}

std::size_t clipIndex(const resources::Mesh &mesh, const char *name) {
    for (std::size_t i = 0; i < mesh.animations.size(); ++i)
        if (mesh.animations[i].name == name)
            return i;
    throw std::invalid_argument(std::string("character mesh is missing animation clip ") + name);
}

std::size_t jointIndex(const resources::Mesh &mesh, const char *name) {
    for (std::size_t i = 0; i < mesh.skeleton.size(); ++i)
        if (mesh.skeleton[i].name == name)
            return i;
    throw std::invalid_argument(std::string("character mesh is missing joint ") + name);
}

scene::Entity presentationEntity(std::uint64_t id, std::string name, std::string mesh,
                                 core::Vec3 position, core::Vec3 scale, core::Vec3 rotation,
                                 std::array<float, 4> tint) {
    scene::Entity entity;
    entity.id = id;
    entity.name = std::move(name);
    entity.meshAsset = std::move(mesh);
    entity.transform = {position, scale, rotation};
    entity.tint = tint;
    entity.collider.shape = scene::ColliderShape::None;
    entity.collider.collisionEnabled = false;
    entity.collider.queryEnabled = false;
    return entity;
}

} // namespace

LocomotionWeights locomotionWeights(float horizontalSpeed) {
    const float speed = std::isfinite(horizontalSpeed) ? std::max(0.f, horizontalSpeed) : 0.f;
    LocomotionWeights weights{0, 0, 0, 0};
    if (speed <= walkSpeed) {
        const float t = speed / walkSpeed;
        weights.idle = 1 - t;
        weights.walk = t;
    } else if (speed <= jogSpeed) {
        const float t = (speed - walkSpeed) / (jogSpeed - walkSpeed);
        weights.walk = 1 - t;
        weights.jog = t;
    } else if (speed <= sprintSpeed) {
        const float t = (speed - jogSpeed) / (sprintSpeed - jogSpeed);
        weights.jog = 1 - t;
        weights.sprint = t;
    } else {
        weights.sprint = 1;
    }
    return weights;
}

UpperBodyAction upperBodyAction(const WeaponState &weapon, float fireRecentSeconds) {
    if (weapon.reloading)
        return UpperBodyAction::Reload;
    if (fireRecentSeconds >= 0 && fireRecentSeconds < fireHoldSeconds)
        return UpperBodyAction::Fire;
    return UpperBodyAction::Aim;
}

float reloadPlaybackRate(float clipSeconds, float reloadSeconds) {
    if (!(clipSeconds > 0) || !(reloadSeconds > 0) || !std::isfinite(clipSeconds) ||
        !std::isfinite(reloadSeconds))
        return 1;
    return clipSeconds / reloadSeconds;
}

core::Vec3 aimForward(float yaw, float pitch) {
    return {-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
}

core::Vec3 aimEuler(float yaw, float pitch, float roll) {
    return {pitch, yaw, roll};
}

core::Vec3 eulerFromRotation(const core::Mat4 &m) {
    // core::modelMatrix composes Rz * Ry * Rx.
    const float sy = std::clamp(-m.at(2, 0), -1.f, 1.f);
    const float y = std::asin(sy);
    if (std::abs(sy) > .9999f) {
        // Gimbal lock: fold Z into X.
        return {std::atan2(-m.at(1, 2), m.at(1, 1)), y, 0};
    }
    return {std::atan2(m.at(2, 1), m.at(2, 2)), y, std::atan2(m.at(1, 0), m.at(0, 0))};
}

core::Vec3 solveTwoBoneElbow(core::Vec3 shoulder, core::Vec3 target, core::Vec3 pole, float upper,
                             float lower, core::Vec3 &reached) {
    const auto toTarget = sub(target, shoulder);
    const auto direction = normalized(toTarget);
    const float minimum = std::abs(upper - lower) + 1e-4f;
    const float maximum = upper + lower - 1e-4f;
    const float distance = std::clamp(length(toTarget), minimum, maximum);
    reached = add(shoulder, scaled(direction, distance));
    auto bend = sub(pole, shoulder);
    bend = sub(bend, scaled(direction, dot(bend, direction)));
    bend = normalized(bend, normalized(cross(direction, {1, 0, 0}), {0, 1, 0}));
    const float along = (upper * upper - lower * lower + distance * distance) / (2 * distance);
    const float height = std::sqrt(std::max(0.f, upper * upper - along * along));
    return add(add(shoulder, scaled(direction, along)), scaled(bend, height));
}

std::string ammoText(const WeaponState &weapon) {
    if (weapon.reloading)
        return "RELOADING";
    if (weapon.magazine <= 0 && weapon.reserve <= 0)
        return "EMPTY";
    return std::to_string(weapon.magazine) + " / " + std::to_string(weapon.reserve);
}

struct CharacterPresentation::Impl {
    CharacterAssets assets;
    std::size_t idle = 0, walk = 0, jog = 0, sprint = 0, jump = 0, aimNeutral = 0;
    std::size_t head = 0, neck = 0;
    struct Arm {
        std::size_t upper = 0, fore = 0, hand = 0, middle = 0, index = 0, pinky = 0;
    };
    Arm rightArm, leftArm;
    std::vector<bool> upperBody;
    Rot meshFromSkeleton;    // rotation part of mesh.meshBindInverse
    core::Vec3 meshOffset{}; // translation part of mesh.meshBindInverse

    float locomotionPhase = 0;
    float clock = 0;
    float airWeight = 0;
    float sprintWeight = 0;
    float sinceShot = -1;
    float recoil = 0; // 0..1 spring state of the visual kick
    float recoilVelocity = 0;
    float cameraKick = 0;
    float bobPhase = 0;
    float landing = 0;
    bool wasGrounded = true;

    struct Effect {
        scene::Entity entity;
        float remaining = 0;
        float lifetime = 0;
        core::Vec3 baseScale;
        bool shrink = false;
    };
    std::vector<Effect> effects;
    std::uint64_t nextEffect = 0;

    explicit Impl(CharacterAssets source) : assets(std::move(source)) {
        if (!assets.body || assets.body->skeleton.empty() ||
            assets.body->skin.size() != assets.body->vertices.size())
            throw std::invalid_argument("character body must be a skinned mesh");
        const auto &mesh = *assets.body;
        idle = clipIndex(mesh, "Idle_Loop");
        walk = clipIndex(mesh, "Walk_Loop");
        jog = clipIndex(mesh, "Jog_Fwd_Loop");
        sprint = clipIndex(mesh, "Sprint_Loop");
        jump = clipIndex(mesh, "Jump_Loop");
        aimNeutral = clipIndex(mesh, "Pistol_Aim_Neutral");
        head = jointIndex(mesh, "DEF-head");
        neck = jointIndex(mesh, "DEF-neck");
        const auto arm = [&](const char *side) {
            const std::string s = side;
            return Arm{jointIndex(mesh, ("DEF-upper_arm." + s).c_str()),
                       jointIndex(mesh, ("DEF-forearm." + s).c_str()),
                       jointIndex(mesh, ("DEF-hand." + s).c_str()),
                       jointIndex(mesh, ("DEF-f_middle.01." + s).c_str()),
                       jointIndex(mesh, ("DEF-f_index.01." + s).c_str()),
                       jointIndex(mesh, ("DEF-f_pinky.01." + s).c_str())};
        };
        rightArm = arm("R");
        leftArm = arm("L");
        const auto spine = jointIndex(mesh, "DEF-spine.002");
        upperBody.assign(mesh.skeleton.size(), false);
        for (std::size_t i = 0; i < mesh.skeleton.size(); ++i) {
            const auto parent = mesh.skeleton[i].parent;
            upperBody[i] =
                i == spine || (parent >= 0 && upperBody[static_cast<std::size_t>(parent)]);
        }
        const auto &bind = mesh.meshBindInverse;
        meshFromSkeleton.c = {core::Vec3{bind[0], bind[1], bind[2]},
                              core::Vec3{bind[4], bind[5], bind[6]},
                              core::Vec3{bind[8], bind[9], bind[10]}};
        meshOffset = {bind[12], bind[13], bind[14]};
    }

    float duration(std::size_t clip) const {
        return std::max(.001f, assets.body->animations[clip].duration);
    }

    animation::Pose sampleLoop(std::size_t clip, float time) const {
        return animation::samplePose(*assets.body, assets.body->animations[clip],
                                     std::fmod(std::max(0.f, time), duration(clip)));
    }

    animation::Pose bodyPose(const CharacterView &view, float seconds, float speed) {
        const auto w = locomotionWeights(speed);
        const float cycle = w.idle * duration(idle) + w.walk * duration(walk) +
                            w.jog * duration(jog) + w.sprint * duration(sprint);
        locomotionPhase = std::fmod(locomotionPhase + seconds / std::max(.05f, cycle), 1.f);
        animation::Pose pose;
        float accumulated = 0;
        const std::pair<std::size_t, float> clips[]{
            {idle, w.idle}, {walk, w.walk}, {jog, w.jog}, {sprint, w.sprint}};
        for (const auto &[clip, weight] : clips) {
            if (weight <= 0)
                continue;
            auto sampled = sampleLoop(clip, locomotionPhase * duration(clip));
            accumulated += weight;
            pose = pose.empty() ? std::move(sampled)
                                : animation::blendPoses(pose, sampled, weight / accumulated);
        }
        airWeight = approach(airWeight, view.grounded ? 0.f : 1.f, airFadeRate, seconds);
        if (airWeight > 0)
            pose = animation::blendPoses(pose, sampleLoop(jump, clock), airWeight);
        // Torso/shoulders hold a steady two-handed aim; the arms are solved below.
        const auto aim = sampleLoop(aimNeutral, clock);
        for (std::size_t i = 0; i < pose.size(); ++i)
            if (upperBody[i])
                pose[i] = aim[i];
        return pose;
    }

    // Global (skeleton-space) rotations and positions from local TRS, unit scale assumed on the
    // arm chains' ancestors.
    void globals(const animation::Pose &pose, std::vector<Rot> &rotations,
                 std::vector<core::Vec3> &positions) const {
        const auto &skeleton = assets.body->skeleton;
        rotations.resize(pose.size());
        positions.resize(pose.size());
        for (std::size_t i = 0; i < pose.size(); ++i) {
            const auto local = fromQuat(pose[i].rotation);
            const auto parent = skeleton[i].parent;
            if (parent < 0) {
                rotations[i] = local;
                positions[i] = pose[i].translation;
            } else {
                const auto p = static_cast<std::size_t>(parent);
                rotations[i] = rotations[p] * local;
                positions[i] = add(positions[p], rotations[p].apply(pose[i].translation));
            }
        }
    }

    // Places a wrist on `wrist` (skeleton space) with the hand's knuckle and across-knuckle axes
    // aligned to the requested directions.
    void solveArm(animation::Pose &pose, const Arm &arm, core::Vec3 wrist, core::Vec3 pole,
                  core::Vec3 knuckles, core::Vec3 across) const {
        const auto &skeleton = assets.body->skeleton;
        std::vector<Rot> rotations;
        std::vector<core::Vec3> positions;
        globals(pose, rotations, positions);
        const auto shoulder = positions[arm.upper];
        const auto elbow = positions[arm.fore];
        const auto hand = positions[arm.hand];
        const float upperLength = length(sub(elbow, shoulder));
        const float lowerLength = length(sub(hand, elbow));
        core::Vec3 reached;
        const auto target =
            solveTwoBoneElbow(shoulder, wrist, pole, upperLength, lowerLength, reached);

        const auto parentOf = [&](std::size_t joint) {
            return rotations[static_cast<std::size_t>(skeleton[joint].parent)];
        };
        // Upper arm: swing the elbow onto the solved position.
        const auto upperGlobal =
            fromTo(sub(elbow, shoulder), sub(target, shoulder)) * rotations[arm.upper];
        pose[arm.upper].rotation = toQuat(parentOf(arm.upper).transposed() * upperGlobal);
        // Forearm: re-derive its global from the new upper arm, then aim it at the wrist.
        const auto foreGlobalBefore = upperGlobal * fromQuat(pose[arm.fore].rotation);
        const auto wristBefore = add(target, foreGlobalBefore.apply(pose[arm.hand].translation));
        const auto foreGlobal =
            fromTo(sub(wristBefore, target), sub(reached, target)) * foreGlobalBefore;
        pose[arm.fore].rotation = toQuat(upperGlobal.transposed() * foreGlobal);
        // Hand: orient knuckles and the index->pinky line onto the grip directions.
        const auto handGlobal = foreGlobal * fromQuat(pose[arm.hand].rotation);
        const auto knuckleLocal = pose[arm.middle].translation;
        const auto acrossLocal = sub(pose[arm.index].translation, pose[arm.pinky].translation);
        const auto currentKnuckles = handGlobal.apply(knuckleLocal);
        const auto currentAcross = handGlobal.apply(acrossLocal);
        const auto aligned =
            alignFrames(currentKnuckles, currentAcross, knuckles, across) * handGlobal;
        pose[arm.hand].rotation = toQuat(foreGlobal.transposed() * aligned);
    }

    void spawn(std::string mesh, core::Vec3 position, core::Vec3 scale, core::Vec3 rotation,
               std::array<float, 4> tint, float lifetime, bool shrink) {
        // Bounded pool: the oldest effect is recycled so automatic fire cannot grow it forever.
        constexpr std::size_t maxEffects = 48;
        if (effects.size() >= maxEffects)
            effects.erase(effects.begin());
        effects.push_back({presentationEntity(characterEffectBaseId + (nextEffect++ % 4096), "fx",
                                              std::move(mesh), position, scale, rotation, tint),
                           lifetime, lifetime, scale, shrink});
    }

    CharacterFrame advance(const CharacterView &view, float seconds) {
        if (!std::isfinite(seconds) || seconds < 0)
            throw std::invalid_argument("character presentation needs a finite non-negative step");
        clock += seconds;
        const float speed =
            std::sqrt(view.velocity.x * view.velocity.x + view.velocity.z * view.velocity.z);
        auto pose = bodyPose(view, seconds, speed);

        CharacterFrame frame;
        if (view.combat.shots > 0)
            sinceShot = 0;
        else if (sinceShot >= 0)
            sinceShot += seconds;
        frame.action = upperBodyAction(view.weapon, sinceShot);

        // --- Procedural rifle motion --------------------------------------------------------
        // Recoil: an underdamped spring kicked per shot (visual), plus a recovering camera kick.
        if (view.combat.shots > 0) {
            recoilVelocity += 9.f * static_cast<float>(view.combat.shots);
            cameraKick = std::min(.06f, cameraKick + .011f * static_cast<float>(view.combat.shots));
        }
        const float stiffness = 260, damping = 22;
        recoilVelocity += (-stiffness * recoil - damping * recoilVelocity) * seconds;
        recoil += recoilVelocity * seconds;
        cameraKick = approach(cameraKick, 0, .30f, seconds);
        const bool sprinting = view.grounded && speed > jogSpeed + .5f && !view.weapon.reloading;
        sprintWeight = approach(sprintWeight, sprinting ? 1.f : 0.f, 6, seconds);
        if (view.grounded && !wasGrounded)
            landing = 1;
        wasGrounded = view.grounded;
        landing = approach(landing, 0, 4, seconds);
        const float moving = view.grounded ? std::min(1.f, speed / jogSpeed) : 0;
        bobPhase += seconds * (2 * pi) * (1.1f + .9f * moving);
        const float breathe = std::sin(clock * 1.7f);

        float reloadProgress = -1;
        if (view.weapon.reloading) {
            const float total = std::max(.01f, view.reloadSeconds);
            reloadProgress = clamp01(1 - view.weapon.reloadRemaining / total);
        }
        // Reload choreography (0..1): tilt in, magazine out (left hand down), new magazine in,
        // slap back to the handguard; rifle roll/pitch peak in the middle.
        const float reloadTilt = reloadProgress < 0 ? 0 : std::sin(pi * reloadProgress);

        frame.camera = view.camera;
        frame.camera.pitch = std::clamp(view.camera.pitch + cameraKick, -1.5f, 1.5f);
        const float yaw = frame.camera.yaw;
        const float pitch = frame.camera.pitch;
        const auto forward = aimForward(yaw, pitch);
        const core::Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
        const auto up = cross(right, forward);

        const float bobX = std::sin(bobPhase * .5f) * .010f * moving;
        const float bobY = -std::abs(std::cos(bobPhase * .5f)) * .012f * moving;
        float offsetForward = viewForward - .055f * recoil - .03f * sprintWeight;
        float offsetRight = viewRight + bobX - .05f * sprintWeight;
        float offsetUp = viewUp + bobY + .0025f * breathe - .03f * landing - .045f * sprintWeight -
                         .035f * reloadTilt;
        // Rifle-local rotation (muzzle up / yaw toward camera-left / roll) on top of the aim.
        const float muzzleUp =
            .09f * recoil + .004f * breathe - .25f * reloadTilt - .30f * sprintWeight;
        const float muzzleLeft = .03f * bobX * 30 + .55f * sprintWeight + .12f * reloadTilt;
        const float roll = .45f * reloadTilt + .25f * sprintWeight;

        const auto riflePosition =
            add(add(add(frame.camera.position, scaled(forward, offsetForward)),
                    scaled(right, offsetRight)),
                scaled(up, offsetUp));
        // Model +Z is the muzzle. Ry(yaw + pi) * Rx(-pitch) points it along the aim; local
        // procedural rotations are applied in model space first.
        const Rot rifleRotation =
            rotY(yaw + pi) * rotX(-pitch) * rotY(muzzleLeft) * rotX(-muzzleUp) * rotZ(roll);
        const auto socket = [&](core::Vec3 local) {
            return add(riflePosition, rifleRotation.apply(local));
        };
        core::Mat4 rotationMatrix = core::identity();
        for (int column = 0; column < 3; ++column) {
            rotationMatrix.at(0, column) = rifleRotation.c[column].x;
            rotationMatrix.at(1, column) = rifleRotation.c[column].y;
            rotationMatrix.at(2, column) = rifleRotation.c[column].z;
        }
        frame.rifle =
            presentationEntity(characterRifleId, "Player Rifle", assets.rifleAsset, riflePosition,
                               assets.rifleSize, eulerFromRotation(rotationMatrix), {1, 1, 1, 1});
        frame.rifle.textureAsset = assets.rifleTexture;
        frame.muzzle = socket(assets.muzzleSocket);

        // --- Body placement and two-hand IK -------------------------------------------------
        const float bodyYaw = yaw + pi + (view.firstPerson ? stanceTwist : 0.f);
        const core::Vec3 flatForward{-std::sin(yaw), 0, -std::cos(yaw)};
        auto bodyOrigin = view.feet;
        if (view.firstPerson)
            bodyOrigin = add(bodyOrigin, scaled(flatForward, bodyForward));
        const Rot bodyRotation = rotY(bodyYaw);
        const Rot skeletonFromWorld = (bodyRotation * meshFromSkeleton).transposed();
        const auto toSkeleton = [&](core::Vec3 world) {
            const auto meshPoint = bodyRotation.transposed().apply(sub(world, bodyOrigin));
            return meshFromSkeleton.transposed().apply(sub(meshPoint, meshOffset));
        };
        const auto toSkeletonDirection = [&](core::Vec3 world) {
            return skeletonFromWorld.apply(world);
        };

        // Right hand on the pistol grip: knuckles run forward-down along the grip, index above
        // pinky. Left hand under the handguard, or travelling to the magazine during reloads.
        const auto rifleUp = rifleRotation.apply({0, 1, 0});
        const auto rifleForward = rifleRotation.apply({0, 0, 1});
        const auto rifleSide = rifleRotation.apply({1, 0, 0}); // camera-left of the rifle
        const auto rightKnuckles =
            normalized(add(scaled(rifleForward, .55f), scaled(rifleUp, -.8f)));
        const auto rightAcross = normalized(add(scaled(rifleUp, .8f), scaled(rifleForward, .55f)));
        const auto rightPalm = socket(assets.gripSocket);
        const auto rightWrist =
            sub(add(rightPalm, scaled(rifleSide, -.035f)), scaled(rightKnuckles, palmToWrist));

        core::Vec3 leftPalm = socket(assets.handguardSocket);
        auto leftKnuckles = normalized(add(scaled(rifleSide, -.85f), scaled(rifleUp, .3f)));
        auto leftAcross = rifleForward;
        if (reloadProgress >= 0) {
            const auto magazine = socket(assets.magazineSocket);
            const auto pouch = add(add(magazine, scaled(up, -.35f)), scaled(right, -.12f));
            const float p = reloadProgress;
            if (p < .25f)
                leftPalm = lerp(leftPalm, magazine, smooth(p / .25f));
            else if (p < .5f)
                leftPalm = lerp(magazine, pouch, smooth((p - .25f) / .25f));
            else if (p < .75f)
                leftPalm = lerp(pouch, magazine, smooth((p - .5f) / .25f));
            else
                leftPalm =
                    lerp(magazine, socket(assets.handguardSocket), smooth((p - .75f) / .25f));
            leftKnuckles = normalized(add(scaled(rifleForward, .6f), scaled(rifleUp, -.4f)));
        }
        frame.rightGrip = rightPalm;
        frame.leftGrip = leftPalm;
        const auto leftWrist =
            sub(add(leftPalm, scaled(rifleUp, -.03f)), scaled(leftKnuckles, palmToWrist));

        // Elbows: down and outward, the right one tucked back, the left one under the rifle.
        const auto rightPole = add(add(rightWrist, scaled(up, -.6f)), scaled(right, .35f));
        const auto leftPole = add(add(leftWrist, scaled(up, -.7f)), scaled(right, -.15f));
        if (view.firstPerson) {
            solveArm(pose, rightArm, toSkeleton(rightWrist), toSkeleton(rightPole),
                     toSkeletonDirection(rightKnuckles), toSkeletonDirection(rightAcross));
            solveArm(pose, leftArm, toSkeleton(leftWrist), toSkeleton(leftPole),
                     toSkeletonDirection(leftKnuckles), toSkeletonDirection(leftAcross));
            // The owner never sees their own head: collapse it into the neck (UE "owner no see").
            pose[neck].scale = {.0001f, .0001f, .0001f};
            pose[head].scale = {.0001f, .0001f, .0001f};
        }
        frame.bodyVertices = animation::deformPose(*assets.body, pose);
        frame.body = presentationEntity(characterBodyId, "Player Character", assets.bodyAsset,
                                        bodyOrigin, {1, 1, 1}, {0, bodyYaw, 0}, assets.bodyTint);
        frame.body.textureAsset = assets.bodyTexture;
        if (!view.firstPerson) {
            // Third person: the rifle follows the animated right hand.
            const auto joints = animation::poseJointMatrices(*assets.body, pose);
            const auto &hand = joints[rightArm.hand];
            const core::Vec3 handMesh{hand.at(0, 3), hand.at(1, 3), hand.at(2, 3)};
            const auto handWorld = add(bodyOrigin, bodyRotation.apply(handMesh));
            const auto offset = sub(handWorld, socket(assets.gripSocket));
            frame.rifle.transform.position = add(frame.rifle.transform.position, offset);
            frame.muzzle = add(frame.muzzle, offset);
        }

        // --- Shot effects ---------------------------------------------------------------------
        for (const auto &shot : view.combat.shotEnds) {
            spawn("builtin:sphere", frame.muzzle, {.07f, .07f, .07f}, {}, {1.f, .82f, .35f, 1},
                  flashSeconds, false);
            const auto delta = sub(shot.end, frame.muzzle);
            const float distance = length(delta);
            if (distance > .05f) {
                const float tracerYaw = std::atan2(-delta.x, -delta.z);
                const float tracerPitch =
                    std::atan2(delta.y, std::sqrt(delta.x * delta.x + delta.z * delta.z));
                spawn("", add(frame.muzzle, scaled(delta, .5f)), {.01f, .01f, distance},
                      aimEuler(tracerYaw, tracerPitch), {1.f, .9f, .55f, 1}, tracerSeconds, false);
            }
            if (shot.hit)
                spawn("builtin:sphere", shot.end, {.08f, .08f, .08f}, {}, {1.f, .66f, .25f, 1},
                      impactSeconds, true);
        }
        for (auto &effect : effects)
            effect.remaining -= seconds;
        std::erase_if(effects, [](const Effect &effect) { return effect.remaining <= 0; });
        for (auto &effect : effects) {
            auto entity = effect.entity;
            if (effect.shrink) {
                const float t = clamp01(effect.remaining / effect.lifetime);
                entity.transform.scale = scaled(effect.baseScale, .35f + .65f * t);
            }
            frame.effects.push_back(std::move(entity));
        }
        return frame;
    }
};

CharacterPresentation::CharacterPresentation(CharacterAssets assets)
    : impl(std::make_unique<Impl>(std::move(assets))) {}
CharacterPresentation::~CharacterPresentation() = default;

CharacterFrame CharacterPresentation::advance(const CharacterView &view, float deltaSeconds) {
    return impl->advance(view, deltaSeconds);
}

void CharacterPresentation::reset() {
    auto assets = std::move(impl->assets);
    impl = std::make_unique<Impl>(std::move(assets));
}

std::optional<CharacterAssets> loadDefaultCharacter(resources::ResourceManager &resources,
                                                    std::string &diagnostic) {
    constexpr const char *body = "third-party/quaternius-ual/mannequin.glb";
    constexpr const char *rifle = "third-party/quaternius-guns/AssaultRifle2_1.glb";
    constexpr const char *texture = "third-party/quaternius-guns/AssaultRifle2_1-palette.png";
    const auto mesh = resources.loadMesh(body);
    if (!mesh) {
        diagnostic = "character body unavailable: " + mesh.info.diagnostic.describe();
        return std::nullopt;
    }
    const auto weapon = resources.loadMesh(rifle);
    if (!weapon) {
        diagnostic = "character rifle unavailable: " + weapon.info.diagnostic.describe();
        return std::nullopt;
    }
    CharacterAssets assets;
    assets.body = mesh.data;
    assets.bodyAsset = body;
    assets.rifleAsset = rifle;
    assets.rifleTexture = texture;
    assets.rifleSize = weapon.data->authoredSize;
    assets.bodyTexture = "materials/white.png";
    return assets;
}

void appendCharacterEntities(std::vector<scene::Entity> &entities, const CharacterFrame &frame) {
    entities.push_back(frame.body);
    entities.push_back(frame.rifle);
    entities.insert(entities.end(), frame.effects.begin(), frame.effects.end());
}

} // namespace fps::gameplay
