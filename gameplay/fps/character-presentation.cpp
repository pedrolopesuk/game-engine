#include "gameplay/fps/character-presentation.hpp"

#include "engine/resources/resource-manager.hpp"

#include <algorithm>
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

// How long a shot keeps the upper body in the fire pose, and fade rates (1/s).
constexpr float fireHoldSeconds = .18f;
constexpr float upperFadeRate = 14;
constexpr float airFadeRate = 10;

// First-person weapon placement in camera space (forward, right, up), metres: lower right of the
// view like the UE template. The body is moved so the animated right hand holds this grip, which
// keeps hands on the rifle without IK. The rifle centre sits ahead of the grip.
constexpr float viewGripForward = .46f;
constexpr float viewGripRight = .17f;
constexpr float viewGripUp = -.20f;
constexpr float rifleAheadOfGrip = .10f;
// Limits how far the body may be displaced to reach the grip (keeps legs under the camera).
constexpr float maxBodyCorrection = .6f;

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

core::Vec3 add(core::Vec3 a, core::Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
core::Vec3 scaled(core::Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}
float length(core::Vec3 v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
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

scene::Entity effectEntity(std::uint64_t id, std::string mesh, core::Vec3 position,
                           core::Vec3 scale, core::Vec3 rotation, std::array<float, 4> tint) {
    scene::Entity entity;
    entity.id = id;
    entity.name = "fx";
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
    // core::modelMatrix applies X then Y then Z. Pitching about X first and yawing about Y keeps
    // a -Z-forward model aligned with aimForward; roll would need Z first, so it is folded in as
    // a small extra Z rotation which is visually indistinguishable for weapon tilts.
    return {pitch, yaw, roll};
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
    std::size_t idle = 0, walk = 0, jog = 0, sprint = 0, jump = 0;
    std::size_t aimNeutral = 0, aimUp = 0, aimDown = 0, shoot = 0, reload = 0;
    std::size_t head = 0, neck = 0, handRight = 0;
    std::vector<bool> upperBody;

    float locomotionPhase = 0;
    float aimTime = 0;
    float airWeight = 0;
    float fireWeight = 0;
    float reloadWeight = 0;
    float sinceShot = -1;
    float recoil = 0;
    float bobPhase = 0;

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
        aimUp = clipIndex(mesh, "Pistol_Aim_Up");
        aimDown = clipIndex(mesh, "Pistol_Aim_Down");
        shoot = clipIndex(mesh, "Pistol_Shoot");
        reload = clipIndex(mesh, "Pistol_Reload");
        head = jointIndex(mesh, "DEF-head");
        neck = jointIndex(mesh, "DEF-neck");
        handRight = jointIndex(mesh, "DEF-hand.R");
        // Upper body = spine.002 and everything parented below it (chest, neck, head, arms).
        const auto spine = jointIndex(mesh, "DEF-spine.002");
        upperBody.assign(mesh.skeleton.size(), false);
        for (std::size_t i = 0; i < mesh.skeleton.size(); ++i) {
            const auto parent = mesh.skeleton[i].parent;
            upperBody[i] =
                i == spine || (parent >= 0 && upperBody[static_cast<std::size_t>(parent)]);
        }
    }

    float duration(std::size_t clip) const {
        return std::max(.001f, assets.body->animations[clip].duration);
    }

    animation::Pose sampleLoop(std::size_t clip, float time) const {
        const float d = duration(clip);
        return animation::samplePose(*assets.body, assets.body->animations[clip],
                                     std::fmod(std::max(0.f, time), d));
    }

    animation::Pose sampleClamped(std::size_t clip, float time) const {
        return animation::samplePose(*assets.body, assets.body->animations[clip],
                                     std::clamp(time, 0.f, duration(clip)));
    }

    animation::Pose lowerBody(const CharacterView &view, float seconds) {
        const float speed =
            std::sqrt(view.velocity.x * view.velocity.x + view.velocity.z * view.velocity.z);
        const auto w = locomotionWeights(speed);
        const float cycle = w.idle * duration(idle) + w.walk * duration(walk) +
                            w.jog * duration(jog) + w.sprint * duration(sprint);
        locomotionPhase = std::fmod(locomotionPhase + seconds / std::max(.05f, cycle), 1.f);
        bobPhase += seconds * (speed > .2f ? 2 * pi / std::max(.05f, cycle) : 0);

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
            pose = animation::blendPoses(pose, sampleLoop(jump, aimTime), airWeight);
        return pose;
    }

    animation::Pose upperBodyPose(const CharacterView &view, float seconds) {
        aimTime += seconds;
        auto pose = sampleLoop(aimNeutral, aimTime);
        const float pitch = view.camera.pitch;
        const float limit = pi / 3;
        if (pitch > 0)
            pose = animation::blendPoses(pose, sampleLoop(aimUp, aimTime), clamp01(pitch / limit));
        else if (pitch < 0)
            pose =
                animation::blendPoses(pose, sampleLoop(aimDown, aimTime), clamp01(-pitch / limit));

        if (view.combat.shots > 0)
            sinceShot = 0;
        else if (sinceShot >= 0)
            sinceShot += seconds;
        const auto action = upperBodyAction(view.weapon, sinceShot);
        fireWeight = approach(fireWeight, action == UpperBodyAction::Fire ? 1.f : 0.f,
                              upperFadeRate, seconds);
        reloadWeight = approach(reloadWeight, action == UpperBodyAction::Reload ? 1.f : 0.f,
                                upperFadeRate * .5f, seconds);
        if (fireWeight > 0)
            pose = animation::blendPoses(pose, sampleClamped(shoot, std::max(0.f, sinceShot)),
                                         fireWeight);
        if (reloadWeight > 0) {
            // Clip time follows the simulated reload so the magazine swap lands on time.
            const float total = std::max(.01f, view.reloadSeconds);
            const float progress =
                view.weapon.reloading ? clamp01(1 - view.weapon.reloadRemaining / total) : 1.f;
            pose = animation::blendPoses(pose, sampleClamped(reload, progress * duration(reload)),
                                         reloadWeight);
        }
        return pose;
    }

    void spawn(std::string mesh, core::Vec3 position, core::Vec3 scale, core::Vec3 rotation,
               std::array<float, 4> tint, float lifetime, bool shrink) {
        // Bounded pool: the oldest effect is recycled so automatic fire cannot grow it forever.
        constexpr std::size_t maxEffects = 48;
        if (effects.size() >= maxEffects)
            effects.erase(effects.begin());
        effects.push_back({effectEntity(characterEffectBaseId + (nextEffect++ % 4096),
                                        std::move(mesh), position, scale, rotation, tint),
                           lifetime, lifetime, scale, shrink});
    }

    CharacterFrame advance(const CharacterView &view, float seconds) {
        if (!std::isfinite(seconds) || seconds < 0)
            throw std::invalid_argument("character presentation needs a finite non-negative step");
        const auto &mesh = *assets.body;
        auto pose = lowerBody(view, seconds);
        const auto upper = upperBodyPose(view, seconds);
        for (std::size_t i = 0; i < pose.size(); ++i)
            if (upperBody[i])
                pose[i] = upper[i];
        if (view.firstPerson) {
            // The owner never sees their own head: collapse it into the neck (UE "owner no see").
            pose[neck].scale = {.0001f, .0001f, .0001f};
            pose[head].scale = {.0001f, .0001f, .0001f};
        }

        CharacterFrame frame;
        frame.action = upperBodyAction(view.weapon, sinceShot);
        frame.bodyVertices = animation::deformPose(mesh, pose);
        const auto joints = animation::poseJointMatrices(mesh, pose);

        // Camera: presentation-only recoil kick that recovers quickly.
        if (view.combat.shots > 0)
            recoil = std::min(.08f, recoil + .014f * static_cast<float>(view.combat.shots));
        recoil = approach(recoil, 0, .35f, seconds);
        frame.camera = view.camera;
        frame.camera.pitch = std::clamp(view.camera.pitch + recoil, -1.5f, 1.5f);

        const float yaw = view.camera.yaw;
        const float pitch = frame.camera.pitch;
        const auto forward = aimForward(yaw, pitch);
        const core::Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
        const core::Vec3 up{-std::sin(yaw) * -std::sin(pitch), std::cos(pitch),
                            -std::cos(yaw) * -std::sin(pitch)};

        // Body: the mannequin faces +Z, the engine looks down -Z, so it is turned half a circle.
        const float bodyYaw = yaw + pi;
        const auto &hand = joints[handRight];
        const core::Vec3 handLocal{hand.at(0, 3), hand.at(1, 3), hand.at(2, 3)};
        const float c = std::cos(bodyYaw), s = std::sin(bodyYaw);
        const core::Vec3 handOffset{c * handLocal.x + s * handLocal.z, handLocal.y,
                                    -s * handLocal.x + c * handLocal.z};
        const float speed =
            std::sqrt(view.velocity.x * view.velocity.x + view.velocity.z * view.velocity.z);
        const float bob = view.grounded ? std::min(1.f, speed / jogSpeed) : 0;
        const float swayX = std::sin(bobPhase) * .012f * bob;
        const float swayY = std::abs(std::cos(bobPhase)) * .010f * bob;

        auto bodyOrigin = view.feet;
        core::Vec3 grip;
        if (view.firstPerson) {
            // Viewmodel grip in camera space (recoil pushes it back, movement sways it).
            grip = add(frame.camera.position,
                       scaled(forward, viewGripForward - recoil * .6f - .08f * reloadWeight));
            grip = add(grip, scaled(right, viewGripRight + swayX));
            grip = add(grip, scaled(up, viewGripUp - swayY - .05f * reloadWeight));
            core::Vec3 correction{grip.x - (view.feet.x + handOffset.x),
                                  grip.y - (view.feet.y + handOffset.y),
                                  grip.z - (view.feet.z + handOffset.z)};
            const float distance = length(correction);
            if (distance > maxBodyCorrection)
                correction = scaled(correction, maxBodyCorrection / distance);
            bodyOrigin = add(view.feet, correction);
        } else {
            grip = add(add(view.feet, handOffset), scaled(up, .02f));
        }
        frame.body.id = characterBodyId;
        frame.body.name = "Player Character";
        frame.body.meshAsset = assets.bodyAsset;
        frame.body.transform = {bodyOrigin, {1, 1, 1}, {0, bodyYaw, 0}};
        frame.body.tint = assets.bodyTint;
        frame.body.textureAsset = assets.bodyTexture;
        frame.body.collider.shape = scene::ColliderShape::None;
        frame.body.collider.collisionEnabled = false;
        frame.body.collider.queryEnabled = false;

        // Rifle: held at the grip, oriented by the aim so shots and the barrel agree regardless
        // of the clip's wrist angles. Reload tilts it down and rolls it in.
        const auto rifleCentre = add(grip, scaled(forward, rifleAheadOfGrip));
        frame.rifle.id = characterRifleId;
        frame.rifle.name = "Player Rifle";
        frame.rifle.meshAsset = assets.rifleAsset;
        frame.rifle.textureAsset = assets.rifleTexture;
        const float riflePitch = pitch - .55f * reloadWeight;
        const float rifleRoll = .6f * reloadWeight;
        // A +Z-forward model is turned half a circle with the pitch mirrored to face the aim.
        frame.rifle.transform = {rifleCentre, assets.rifleSize,
                                 assets.rifleFacesPositiveZ
                                     ? aimEuler(yaw + pi, -riflePitch, -rifleRoll)
                                     : aimEuler(yaw, riflePitch, rifleRoll)};
        frame.rifle.collider.shape = scene::ColliderShape::None;
        frame.rifle.collider.collisionEnabled = false;
        frame.rifle.collider.queryEnabled = false;
        frame.muzzle = add(rifleCentre, scaled(forward, assets.rifleSize.z * .5f));

        // Effects: muzzle flash at the barrel, a tracer to each shot end and a spark on hits.
        for (const auto &shot : view.combat.shotEnds) {
            spawn("builtin:sphere", frame.muzzle, {.09f, .09f, .09f}, {}, {1.f, .82f, .35f, 1},
                  flashSeconds, false);
            const core::Vec3 delta{shot.end.x - frame.muzzle.x, shot.end.y - frame.muzzle.y,
                                   shot.end.z - frame.muzzle.z};
            const float distance = length(delta);
            if (distance > .05f) {
                const float tracerYaw = std::atan2(-delta.x, -delta.z);
                const float tracerPitch =
                    std::atan2(delta.y, std::sqrt(delta.x * delta.x + delta.z * delta.z));
                spawn("", add(frame.muzzle, scaled(delta, .5f)), {.012f, .012f, distance},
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

std::optional<CharacterAssets> loadDefaultCharacter(resources::ResourceManager &resources,
                                                    std::string &diagnostic) {
    constexpr const char *body = "third-party/quaternius-ual/mannequin.glb";
    constexpr const char *rifle = "third-party/kenney-blaster-kit/models/blaster-k.glb";
    constexpr const char *texture = "third-party/kenney-blaster-kit/models/Textures/colormap.png";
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
    CharacterAssets assets{mesh.data, body, rifle, texture, weapon.data->authoredSize};
    assets.bodyTexture = "materials/white.png";
    return assets;
}

void appendCharacterEntities(std::vector<scene::Entity> &entities, const CharacterFrame &frame) {
    entities.push_back(frame.body);
    entities.push_back(frame.rifle);
    entities.insert(entities.end(), frame.effects.begin(), frame.effects.end());
}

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

} // namespace fps::gameplay
