#pragma once

// Data-driven gameplay content assets (ADR 0048): Physical Materials (.fpsphysmat), Effects
// (.fpsfx), Sound Cues (.fpscue), Destruction Presets (.fpsdestruct) and the runtime Project
// Settings (project.fpssettings). Every type is a versioned text document whose fields are
// declared once through `visit` (asset-schema.hpp); parse/serialize/validate are shared.

#include "engine/scene/asset-schema.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fps::scene {

// ---------------------------------------------------------------------------------------------
// Shared enums

enum class SurfaceType : std::uint8_t {
    Default = 0,
    Concrete = 1,
    Wood = 2,
    Metal = 3,
    Glass = 4,
    Dirt = 5,
    Flesh = 6,
    Plastic = 7,
    Custom = 8
};
inline constexpr EnumName surfaceTypeNames[]{{"default", 0}, {"concrete", 1}, {"wood", 2},
                                             {"metal", 3},   {"glass", 4},    {"dirt", 5},
                                             {"flesh", 6},   {"plastic", 7},  {"custom", 8}};

// Damage categories. Physical materials scale incoming damage per type (BF-style resistances).
enum class DamageType : std::uint8_t {
    Bullet = 0,      // small arms
    HighCalibre = 1, // rifles/MGs that chew through cover
    Explosive = 2,
    Melee = 3,
    Impact = 4, // vehicles / heavy collisions
    Count = 5
};
inline constexpr EnumName damageTypeNames[]{
    {"bullet", 0}, {"high-calibre", 1}, {"explosive", 2}, {"melee", 3}, {"impact", 4}};
const char *damageTypeName(DamageType type) noexcept;

enum class CameraMode : std::uint8_t { FirstPerson = 0, ThirdPerson = 1, TopDown = 2, Orbit = 3 };
inline constexpr EnumName cameraModeNames[]{
    {"first-person", 0}, {"third-person", 1}, {"top-down", 2}, {"orbit", 3}};
enum class MovementMode : std::uint8_t { Walk = 0, Fall = 1, Fly = 2, Swim = 3 };
inline constexpr EnumName movementModeNames[]{{"walk", 0}, {"fall", 1}, {"fly", 2}, {"swim", 3}};

// ---------------------------------------------------------------------------------------------
// Physical material (Unreal Physical Material)

inline constexpr std::uint32_t physicalMaterialFormatVersion = 1;

struct PhysicalMaterialAsset {
    std::string name = "Physical Material";
    SurfaceType surface = SurfaceType::Concrete;
    float friction = .6f;
    float restitution = .05f;
    float density = 1000;      // kg/m^3 for automatic Dynamic mass and debris pieces
    std::string impactEffect;  // .fpsfx played where a bullet hits
    std::string decalEffect;   // .fpsfx bullet hole (static surfaces only)
    std::string impactSound;   // .fpscue
    std::string footstepSound; // .fpscue (optional)
    std::string breakSound;    // .fpscue used when a destructible of this material breaks
    // Bullet penetration: metres of this material a round passes through (0 = never), and the
    // fraction of damage it keeps afterwards.
    float penetrationDepth = 0;
    float penetrationDamage = .5f;
    // Damage multipliers per DamageType (destruction resistance).
    std::array<float, static_cast<std::size_t>(DamageType::Count)> damageMultiplier{1, 1, 1, 1, 1};

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("surface", surface,
                {.label = "Surface Type",
                 .tooltip = "Gameplay surface category (footsteps, AI, analytics).",
                 .enumNames = surfaceTypeNames});
        v.field("friction", friction, {.label = "Friction", .minimum = 0, .maximum = 4});
        v.field("restitution", restitution, {.label = "Restitution", .minimum = 0, .maximum = 1});
        v.field("density", density, {.label = "Density (kg/m3)", .minimum = 1, .maximum = 30000});
        v.field("impact-effect", impactEffect,
                {.label = "Impact Effect", .extension = ".fpsfx", .category = "Impacts"});
        v.field("decal-effect", decalEffect,
                {.label = "Decal Effect", .extension = ".fpsfx", .category = "Impacts"});
        v.field("impact-sound", impactSound,
                {.label = "Impact Sound", .extension = ".fpscue", .category = "Impacts"});
        v.field("footstep-sound", footstepSound,
                {.label = "Footstep Sound", .extension = ".fpscue", .category = "Impacts"});
        v.field("break-sound", breakSound,
                {.label = "Break Sound", .extension = ".fpscue", .category = "Impacts"});
        v.field("penetration-depth", penetrationDepth,
                {.label = "Penetration (m)",
                 .tooltip = "Thickness of this material a bullet passes through (0 = never).",
                 .minimum = 0,
                 .maximum = 2,
                 .category = "Penetration"});
        v.field("penetration-damage", penetrationDamage,
                {.label = "Damage After",
                 .tooltip = "Fraction of damage a round keeps after passing through.",
                 .minimum = 0,
                 .maximum = 1,
                 .category = "Penetration"});
        static constexpr const char *keys[]{"damage-bullet", "damage-high-calibre",
                                            "damage-explosive", "damage-melee", "damage-impact"};
        static constexpr const char *labels[]{"Bullet", "High Calibre", "Explosive", "Melee",
                                              "Vehicle / Impact"};
        for (std::size_t i = 0; i < damageMultiplier.size(); ++i)
            v.field(keys[i], damageMultiplier[i],
                    {.label = labels[i],
                     .tooltip = "Damage multiplier for this damage type (0 = immune).",
                     .minimum = 0,
                     .maximum = 100,
                     .category = "Damage Resistance"});
    }
    float multiplier(DamageType type) const {
        const auto index = static_cast<std::size_t>(type);
        return index < damageMultiplier.size() ? damageMultiplier[index] : 1.f;
    }
    bool operator==(const PhysicalMaterialAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
// Sound cue

inline constexpr std::uint32_t soundCueFormatVersion = 1;

enum class CueAttenuation : std::uint8_t { InverseDistance = 0, Linear = 1 };
inline constexpr EnumName cueAttenuationNames[]{{"inverse-distance", 0}, {"linear", 1}};
enum class CueBus : std::uint8_t { Sfx = 0, Ambient = 1 };
inline constexpr EnumName cueBusNames[]{{"sfx", 0}, {"ambient", 1}};
enum class CueSelection : std::uint8_t { RoundRobin = 0, Random = 1 };
inline constexpr EnumName cueSelectionNames[]{{"round-robin", 0}, {"random", 1}};

struct SoundCueAsset {
    std::string name = "Sound Cue";
    std::vector<std::string> clips; // .wav variations
    CueSelection selection = CueSelection::RoundRobin;
    FloatRange volume{1, 1};
    FloatRange pitch{1, 1};
    float minimumDistance = 1.5f;
    float maximumDistance = 60;
    CueAttenuation attenuation = CueAttenuation::InverseDistance;
    CueBus bus = CueBus::Sfx;
    int priority = 0;
    bool spatial = true;
    // Max seconds of speed-of-sound delay for sounds heard at a distance from their source
    // (bullet impacts); 0 plays immediately.
    float distanceDelay = 0;

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("clip", clips, {.label = "Clips", .extension = ".wav"});
        v.field("selection", selection, {.label = "Selection", .enumNames = cueSelectionNames});
        v.field("volume", volume, {.label = "Volume", .minimum = 0, .maximum = 4});
        v.field("pitch", pitch, {.label = "Pitch", .minimum = .5f, .maximum = 2});
        v.field("min-distance", minimumDistance,
                {.label = "Min Distance (m)", .minimum = .01f, .maximum = 10000});
        v.field("max-distance", maximumDistance,
                {.label = "Max Distance (m)", .minimum = .01f, .maximum = 10000});
        v.field("attenuation", attenuation,
                {.label = "Attenuation", .enumNames = cueAttenuationNames});
        v.field("bus", bus, {.label = "Bus", .enumNames = cueBusNames});
        v.field("priority", priority, {.label = "Priority", .minimum = -100, .maximum = 100});
        v.field("spatial", spatial, {.label = "Spatial"});
        v.field("distance-delay", distanceDelay,
                {.label = "Max Distance Delay (s)",
                 .tooltip = "Delay by distance / speed of sound, capped here (0 = none).",
                 .minimum = 0,
                 .maximum = 5});
    }
    bool operator==(const SoundCueAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
// Effect (Niagara-lite)

// v2 (ADR 0050) adds the optional transient light (light-* fields); v1 migrates unchanged.
inline constexpr std::uint32_t effectFormatVersion = 2;

// Tracer: a streak flying from the spawn point to the request's end point.
// Flash: a mesh attached at the spawn point along the forward axis (muzzle flash parts).
// Burst: physics-lite particles (sparks, chips, dust, casings).
// Decal: a flat persistent mark on a static surface (bullet hole).
enum class EmitterType : std::uint8_t { Tracer = 0, Flash = 1, Burst = 2, Decal = 3 };
inline constexpr EnumName emitterTypeNames[]{
    {"tracer", 0}, {"flash", 1}, {"burst", 2}, {"decal", 3}};

// Initial direction of burst particles. Normal: around the surface normal. Reflect: normal
// blended with the mirrored ray (ricochet). Forward: along the weapon/ray. Eject: along the
// weapon's right/up axes (casings). Radial: outward in all directions, biased upward.
enum class EmitterDirection : std::uint8_t {
    Normal = 0,
    Reflect = 1,
    Forward = 2,
    Eject = 3,
    Radial = 4
};
inline constexpr EnumName emitterDirectionNames[]{
    {"normal", 0}, {"reflect", 1}, {"forward", 2}, {"eject", 3}, {"radial", 4}};

struct EmitterAsset {
    EmitterType type = EmitterType::Burst;
    std::string mesh = "builtin:cube";
    float probability = 1;     // chance the emitter fires for one spawn request
    FloatRange count{1, 1};    // items per spawn (rounded)
    FloatRange delay{0, 0};    // seconds before the items appear
    FloatRange lifetime{1, 1}; // seconds (decals: 0 = until recycled)
    FloatRange sizeX{.02f, .02f};
    FloatRange sizeY{.02f, .02f};
    FloatRange sizeZ{.02f, .02f};
    bool uniformSize = false; // Y/Z reuse the X sample
    float scaleStart = 1;     // size multiplier over life
    float scaleEnd = 1;
    Color colorStart{1, 1, 1, 1};
    Color colorEnd{1, 1, 1, 1};
    FloatRange shade{1, 1};  // per-item brightness multiplier
    float emissiveStart = 0; // HDR emissive intensity (0 = lit/diffuse)
    float emissiveEnd = 0;
    EmitterDirection direction = EmitterDirection::Normal;
    FloatRange speed{0, 0};       // m/s
    float spread = .5f;           // cone jitter 0..2
    float normalBias = .7f;       // Reflect: share of the normal vs the mirrored ray
    float upward = 0;             // added to the direction's Y before normalising
    float gravity = 9.81f;        // m/s^2 downward (negative rises)
    float drag = 2;               // velocity damping per second
    float stretch = 0;            // Z elongation per m/s of speed (streaks)
    float offset = 0;             // metres along the normal/forward from the spawn point
    float spin = 0;               // tumble rad/s
    bool volumeSpawn = false;     // jitter within the request's volume (debris bursts)
    bool scaleWithExtent = false; // size scales with the request's extent (0.5..2)

    template <typename V> void visit(V &v) {
        v.field("type", type, {.label = "Type", .enumNames = emitterTypeNames});
        v.field("mesh", mesh, {.label = "Mesh", .extension = "mesh"});
        v.field("probability", probability, {.label = "Probability", .minimum = 0, .maximum = 1});
        v.field("count", count, {.label = "Count", .minimum = 0, .maximum = 64});
        v.field("delay", delay, {.label = "Spawn Delay (s)", .minimum = 0, .maximum = 10});
        v.field("lifetime", lifetime, {.label = "Lifetime (s)", .minimum = 0, .maximum = 60});
        v.field("size-x", sizeX, {.label = "Size X (m)", .minimum = 0, .maximum = 20});
        v.field("size-y", sizeY, {.label = "Size Y (m)", .minimum = 0, .maximum = 20});
        v.field("size-z", sizeZ, {.label = "Size Z (m)", .minimum = 0, .maximum = 20});
        v.field("uniform-size", uniformSize, {.label = "Uniform Size"});
        v.field("scale-start", scaleStart, {.label = "Scale Start", .minimum = 0, .maximum = 20});
        v.field("scale-end", scaleEnd, {.label = "Scale End", .minimum = 0, .maximum = 20});
        v.field("color-start", colorStart, {.label = "Colour Start", .minimum = 0, .maximum = 1});
        v.field("color-end", colorEnd, {.label = "Colour End", .minimum = 0, .maximum = 1});
        v.field("shade", shade, {.label = "Shade Jitter", .minimum = 0, .maximum = 4});
        v.field("emissive-start", emissiveStart,
                {.label = "Emissive Start", .minimum = 0, .maximum = 64});
        v.field("emissive-end", emissiveEnd,
                {.label = "Emissive End", .minimum = 0, .maximum = 64});
        v.field("direction", direction, {.label = "Direction", .enumNames = emitterDirectionNames});
        v.field("speed", speed, {.label = "Speed (m/s)", .minimum = 0, .maximum = 2000});
        v.field("spread", spread, {.label = "Spread", .minimum = 0, .maximum = 2});
        v.field("normal-bias", normalBias, {.label = "Normal Bias", .minimum = 0, .maximum = 1});
        v.field("upward", upward, {.label = "Upward Bias", .minimum = -2, .maximum = 2});
        v.field("gravity", gravity, {.label = "Gravity (m/s2)", .minimum = -50, .maximum = 50});
        v.field("drag", drag, {.label = "Drag (1/s)", .minimum = 0, .maximum = 50});
        v.field("stretch", stretch, {.label = "Velocity Stretch", .minimum = 0, .maximum = 10});
        v.field("offset", offset, {.label = "Offset (m)", .minimum = -5, .maximum = 5});
        v.field("spin", spin, {.label = "Spin (rad/s)", .minimum = 0, .maximum = 100});
        v.field("volume-spawn", volumeSpawn, {.label = "Spawn In Volume"});
        v.field("scale-with-extent", scaleWithExtent, {.label = "Scale With Extent"});
    }
    bool operator==(const EmitterAsset &) const = default;
};

struct EffectAsset {
    std::string name = "Effect";
    std::string sound; // .fpscue played when the effect spawns
    FloatRange soundDelay{0, 0};
    float soundVolume = 1;
    // Sampled once per spawn and applied to every emitter's size and offset (and shared roll),
    // so multi-part effects such as a muzzle flash stay coherent.
    FloatRange scaleJitter{1, 1};
    // Transient point light (ADR 0050), e.g. a muzzle flash or explosion lighting the scene.
    // lightIntensity 0 = no light. It sits `lightOffset` metres along the spawn direction and
    // fades out quadratically over `lightLifetime` seconds.
    float lightIntensity = 0;
    Color lightColor{1, .8f, .55f, 1};
    float lightRadius = 4;
    float lightLifetime = .06f;
    float lightOffset = 0;
    std::vector<EmitterAsset> emitters;

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("sound", sound, {.label = "Sound Cue", .extension = ".fpscue"});
        v.field("sound-delay", soundDelay,
                {.label = "Sound Delay (s)", .minimum = 0, .maximum = 10});
        v.field("sound-volume", soundVolume, {.label = "Sound Volume", .minimum = 0, .maximum = 4});
        v.field("scale-jitter", scaleJitter,
                {.label = "Scale Jitter",
                 .tooltip = "Per-spawn size multiplier shared by every emitter.",
                 .minimum = .01f,
                 .maximum = 10});
        v.field("light-intensity", lightIntensity,
                {.label = "Light Intensity",
                 .tooltip = "Transient point light at spawn (0 = none).",
                 .minimum = 0,
                 .maximum = 100000,
                 .category = "Light"});
        v.field("light-color", lightColor,
                {.label = "Light Colour", .minimum = 0, .maximum = 1, .category = "Light"});
        v.field("light-radius", lightRadius,
                {.label = "Light Radius (m)", .minimum = .1f, .maximum = 100, .category = "Light"});
        v.field(
            "light-lifetime", lightLifetime,
            {.label = "Light Lifetime (s)", .minimum = .001f, .maximum = 10, .category = "Light"});
        v.field("light-offset", lightOffset,
                {.label = "Light Offset (m)", .minimum = -5, .maximum = 5, .category = "Light"});
    }
    bool operator==(const EffectAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
// Destruction preset (BF-style)

inline constexpr std::uint32_t destructionPresetFormatVersion = 1;

// Fracture: whole object breaks into pieces at zero health. Dent: never breaks (metal) - it
// plays the dent effect and restores health. Cells: the object is a grid of cells; damage
// removes cells locally (holes) and unsupported cells collapse (structural integrity).
enum class DestructionMode : std::uint8_t { Fracture = 0, Dent = 1, Cells = 2 };
inline constexpr EnumName destructionModeNames[]{{"fracture", 0}, {"dent", 1}, {"cells", 2}};
enum class FragmentShape : std::uint8_t { Chunks = 0, Shards = 1, Planks = 2 };
inline constexpr EnumName fragmentShapeNames[]{{"chunks", 0}, {"shards", 1}, {"planks", 2}};
enum class DebrisPersistence : std::uint8_t { Fade = 0, Persist = 1, Despawn = 2 };
inline constexpr EnumName debrisPersistenceNames[]{{"fade", 0}, {"persist", 1}, {"despawn", 2}};

struct DestructionPresetAsset {
    std::string name = "Destruction Preset";
    DestructionMode mode = DestructionMode::Fracture;
    float health = 100;           // whole-object health (Fracture/Dent)
    float impulseThreshold = 0;   // contact impulse (N s) that breaks it; 0 = never
    float damagedThreshold = .5f; // health fraction at which the Damaged stage starts (0 = none)
    Color damagedTint{.62f, .6f, .58f, 1}; // multiplies the object's tint while Damaged
    std::string damagedMesh;               // optional swap mesh for the Damaged stage
    std::string damagedEffect;             // .fpsfx when entering Damaged (chips/cracks)
    std::string dentEffect;                // .fpsfx for Dent mode
    std::string dustEffect;                // .fpsfx on break / cell removal
    std::string breakSound;                // .fpscue; empty = the physical material's
    // Cells (local destruction + structural integrity)
    float cellSize = .5f;       // metres; the object is split into ~cellSize cubes
    int maxCells = 256;         // per object
    float cellHealth = 60;      // damage one cell absorbs
    float damageRadius = .3f;   // a hit damages cells within this radius (falloff)
    bool anchored = true;       // bottom-layer cells are supported by the ground
    int supportDistance = 0;    // max cells from an anchor before collapsing (0 = unlimited)
    float collapseDelay = .35f; // seconds before unsupported cells fall
    // Fragments / debris
    int fragmentCount = 8;
    int cellFragments = 3;
    FragmentShape shape = FragmentShape::Chunks;
    float splinter = 0;
    FloatRange fragmentSize{.02f, 2};
    float inheritVelocity = 1;
    float spread = .4f;
    float breakImpulse = 2;
    float massScale = 1;
    float debrisLifetime = 10;
    float debrisFade = 2;
    DebrisPersistence persistence = DebrisPersistence::Fade;
    bool debrisCollision = true;

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("mode", mode,
                {.label = "Mode",
                 .tooltip = "Fracture: breaks whole. Dent: never breaks. Cells: local holes and "
                            "structural collapse.",
                 .enumNames = destructionModeNames});
        v.field("health", health, {.label = "Health", .minimum = 1, .maximum = 100000});
        v.field("impulse-threshold", impulseThreshold,
                {.label = "Impulse Threshold", .minimum = 0, .maximum = 1000000});
        v.field("damaged-threshold", damagedThreshold,
                {.label = "Damaged At",
                 .tooltip = "Health fraction where the Damaged stage starts (0 = no stage).",
                 .minimum = 0,
                 .maximum = 1,
                 .category = "Stages"});
        v.field("damaged-tint", damagedTint,
                {.label = "Damaged Tint", .minimum = 0, .maximum = 1, .category = "Stages"});
        v.field("damaged-mesh", damagedMesh,
                {.label = "Damaged Mesh", .extension = "mesh", .category = "Stages"});
        v.field("damaged-effect", damagedEffect,
                {.label = "Damaged Effect", .extension = ".fpsfx", .category = "Stages"});
        v.field("dent-effect", dentEffect,
                {.label = "Dent Effect", .extension = ".fpsfx", .category = "Stages"});
        v.field("dust-effect", dustEffect,
                {.label = "Dust Effect", .extension = ".fpsfx", .category = "Effects"});
        v.field("break-sound", breakSound,
                {.label = "Break Sound", .extension = ".fpscue", .category = "Effects"});
        v.field("cell-size", cellSize,
                {.label = "Cell Size (m)", .minimum = .1f, .maximum = 10, .category = "Cells"});
        v.field("max-cells", maxCells,
                {.label = "Max Cells", .minimum = 1, .maximum = 1024, .category = "Cells"});
        v.field("cell-health", cellHealth,
                {.label = "Cell Health", .minimum = 1, .maximum = 100000, .category = "Cells"});
        v.field("damage-radius", damageRadius,
                {.label = "Hit Radius (m)", .minimum = 0, .maximum = 10, .category = "Cells"});
        v.field("anchored", anchored, {.label = "Anchored To Ground", .category = "Structure"});
        v.field("support-distance", supportDistance,
                {.label = "Support Strength",
                 .tooltip = "Max cells a piece may hang from its nearest anchored cell "
                            "(0 = unlimited).",
                 .minimum = 0,
                 .maximum = 64,
                 .category = "Structure"});
        v.field(
            "collapse-delay", collapseDelay,
            {.label = "Collapse Delay (s)", .minimum = 0, .maximum = 10, .category = "Structure"});
        v.field("fragments", fragmentCount,
                {.label = "Fragments", .minimum = 2, .maximum = 64, .category = "Fragments"});
        v.field("cell-fragments", cellFragments,
                {.label = "Cell Fragments", .minimum = 1, .maximum = 16, .category = "Fragments"});
        v.field("shape", shape,
                {.label = "Shape", .enumNames = fragmentShapeNames, .category = "Fragments"});
        v.field("splinter", splinter,
                {.label = "Splinter", .minimum = 0, .maximum = 1, .category = "Fragments"});
        v.field(
            "fragment-size", fragmentSize,
            {.label = "Size Range (m)", .minimum = .005f, .maximum = 10, .category = "Fragments"});
        v.field("inherit-velocity", inheritVelocity,
                {.label = "Inherit Velocity", .minimum = 0, .maximum = 1, .category = "Fragments"});
        v.field("spread", spread,
                {.label = "Spread", .minimum = 0, .maximum = 1, .category = "Fragments"});
        v.field(
            "break-impulse", breakImpulse,
            {.label = "Break Impulse (m/s)", .minimum = 0, .maximum = 50, .category = "Fragments"});
        v.field("mass-scale", massScale,
                {.label = "Mass Scale", .minimum = .01f, .maximum = 10, .category = "Fragments"});
        v.field(
            "debris-lifetime", debrisLifetime,
            {.label = "Debris Lifetime (s)", .minimum = .1f, .maximum = 600, .category = "Debris"});
        v.field("debris-fade", debrisFade,
                {.label = "Debris Fade (s)", .minimum = 0, .maximum = 10, .category = "Debris"});
        v.field(
            "persistence", persistence,
            {.label = "Persistence", .enumNames = debrisPersistenceNames, .category = "Debris"});
        v.field("debris-collision", debrisCollision,
                {.label = "Debris Collision", .category = "Debris"});
    }
    bool operator==(const DestructionPresetAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
// Character and weapon presentation (ADR 0052)
//
// Unreal split: the Character asset (.fpschar) is the skeletal mesh + Animation Blueprint inputs
// (clip names, joint names for IK, first-person camera), the Weapon asset (.fpsweapon) is the
// weapon Data Asset (mesh, sockets, hold pose, procedural motion tuning). The defaults below are
// exactly the values of the shipped mannequin.fpschar / m4.fpsweapon, so a project that names no
// asset still reproduces the original look. Vectors written (forward, right, up) are metres in
// camera space (forward along the view, right and up perpendicular); socket and hand vectors are
// in the weapon mesh's own space (+Z towards the muzzle, +Y up, +X towards the camera-left).

inline constexpr std::uint32_t characterFormatVersion = 2;
inline constexpr std::uint32_t weaponPresentationFormatVersion = 1;

// How a held weapon is oriented on its character's socket joint (fps-character 2, ADR 0067).
// Aim: the weapon points where its owner aims (yaw and pitch), positioned on the joint. Joint: the
// weapon takes the joint's own orientation plus the socket rotation (like an Unreal socket).
enum class WeaponSocketMode : std::uint8_t { Aim = 0, Joint = 1 };
inline constexpr EnumName weaponSocketModeNames[]{{"aim", 0}, {"joint", 1}};

struct CharacterAsset {
    std::string name = "Mannequin";
    // Body
    std::string bodyMesh = "third-party/quaternius-ual/mannequin.glb"; // skinned mesh
    std::string bodyTexture = "materials/white.png";
    Color bodyTint{.78f, .76f, .74f, 1};
    // Locomotion: clip names inside the body mesh and the speeds (m/s) at which each plays at
    // full weight; adjacent clips cross-blend.
    std::string idleClip = "Idle_Loop";
    std::string walkClip = "Walk_Loop";
    std::string jogClip = "Jog_Fwd_Loop";
    std::string sprintClip = "Sprint_Loop";
    std::string jumpClip = "Jump_Loop";
    std::string aimClip = "Pistol_Aim_Neutral"; // steady two-handed upper body
    float walkSpeed = 1.6f;
    float jogSpeed = 4;
    float sprintSpeed = 7.5f;
    float airBlendRate = 10;      // jump clip blend weight per second
    float firePoseSeconds = .18f; // how long a shot reports the fire pose
    // Skeleton joints used by the IK and the first-person hide list.
    std::string upperBodyRoot = "DEF-spine.002"; // this joint and its children follow the aim clip
    std::string rightUpperArm = "DEF-upper_arm.R";
    std::string rightForearm = "DEF-forearm.R";
    std::string rightHand = "DEF-hand.R";
    std::string rightMiddleFinger = "DEF-f_middle.01.R";
    std::string rightIndexFinger = "DEF-f_index.01.R";
    std::string rightPinkyFinger = "DEF-f_pinky.01.R";
    std::string leftUpperArm = "DEF-upper_arm.L";
    std::string leftForearm = "DEF-forearm.L";
    std::string leftHand = "DEF-hand.L";
    std::string leftMiddleFinger = "DEF-f_middle.01.L";
    std::string leftIndexFinger = "DEF-f_index.01.L";
    std::string leftPinkyFinger = "DEF-f_pinky.01.L";
    // Collapsed to nothing in first person (the owner never sees their own head).
    std::vector<std::string> hiddenJoints{"DEF-head", "DEF-neck"};
    // First person
    Float3 cameraOffset{0, 0, 0};         // eye offset (forward, right, up) from the player camera
    float bodyForward = .10f;             // body ahead of the feet (m)
    float stanceTwist = -.45f;            // radians, shooting stance
    Float3 rightElbowPole{0, .35f, -.6f}; // elbow hint (forward, right, up) from the wrist
    Float3 leftElbowPole{0, -.15f, -.7f};
    // Third person
    float thirdPersonBodyForward = 0;
    float thirdPersonStanceTwist = 0;
    // Held weapon (fps-character 2): the presentation asset a non-player body (a bot) holds, and
    // the skeleton joint ("socket") it is attached to. Empty `heldWeapon` = the project's default
    // weapon. `weaponSocketOffset` is in the weapon's own axes (x, y, z = muzzle, metres; the
    // weapon's grip socket sits on the joint when it is zero); `weaponSocketRotation` is degrees
    // (X, Y, Z) applied after the mode's orientation.
    std::string heldWeapon;
    std::string weaponSocket = "DEF-hand.R";
    WeaponSocketMode weaponSocketMode = WeaponSocketMode::Aim;
    Float3 weaponSocketOffset{0, 0, 0};
    Float3 weaponSocketRotation{0, 0, 0};

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("body-mesh", bodyMesh,
                {.label = "Body Mesh",
                 .tooltip = "Skinned mesh (.glb) with the locomotion clips.",
                 .extension = "mesh",
                 .category = "Body"});
        v.field("body-texture", bodyTexture,
                {.label = "Body Texture", .extension = "image", .category = "Body"});
        v.field("body-tint", bodyTint,
                {.label = "Body Tint", .minimum = 0, .maximum = 1, .category = "Body"});
        v.field("idle-clip", idleClip, {.label = "Idle Clip", .category = "Locomotion"});
        v.field("walk-clip", walkClip, {.label = "Walk Clip", .category = "Locomotion"});
        v.field("jog-clip", jogClip, {.label = "Jog Clip", .category = "Locomotion"});
        v.field("sprint-clip", sprintClip, {.label = "Sprint Clip", .category = "Locomotion"});
        v.field("jump-clip", jumpClip, {.label = "Jump Clip", .category = "Locomotion"});
        v.field("aim-clip", aimClip,
                {.label = "Aim Clip",
                 .tooltip = "Upper-body pose held while the arms are solved by IK.",
                 .category = "Locomotion"});
        v.field(
            "walk-speed", walkSpeed,
            {.label = "Walk Speed (m/s)", .minimum = .1f, .maximum = 50, .category = "Locomotion"});
        v.field(
            "jog-speed", jogSpeed,
            {.label = "Jog Speed (m/s)", .minimum = .1f, .maximum = 50, .category = "Locomotion"});
        v.field("sprint-speed", sprintSpeed,
                {.label = "Sprint Speed (m/s)",
                 .minimum = .1f,
                 .maximum = 50,
                 .category = "Locomotion"});
        v.field("air-blend-rate", airBlendRate,
                {.label = "Air Blend Rate (1/s)",
                 .minimum = .1f,
                 .maximum = 100,
                 .category = "Locomotion"});
        v.field("fire-pose-seconds", firePoseSeconds,
                {.label = "Fire Pose (s)", .minimum = 0, .maximum = 5, .category = "Locomotion"});
        v.field("upper-body-root", upperBodyRoot,
                {.label = "Upper Body Root", .category = "Skeleton"});
        v.field("right-upper-arm", rightUpperArm,
                {.label = "Right Upper Arm", .category = "Skeleton"});
        v.field("right-forearm", rightForearm, {.label = "Right Forearm", .category = "Skeleton"});
        v.field("right-hand", rightHand, {.label = "Right Hand", .category = "Skeleton"});
        v.field("right-middle-finger", rightMiddleFinger,
                {.label = "Right Middle Finger", .category = "Skeleton"});
        v.field("right-index-finger", rightIndexFinger,
                {.label = "Right Index Finger", .category = "Skeleton"});
        v.field("right-pinky-finger", rightPinkyFinger,
                {.label = "Right Pinky Finger", .category = "Skeleton"});
        v.field("left-upper-arm", leftUpperArm,
                {.label = "Left Upper Arm", .category = "Skeleton"});
        v.field("left-forearm", leftForearm, {.label = "Left Forearm", .category = "Skeleton"});
        v.field("left-hand", leftHand, {.label = "Left Hand", .category = "Skeleton"});
        v.field("left-middle-finger", leftMiddleFinger,
                {.label = "Left Middle Finger", .category = "Skeleton"});
        v.field("left-index-finger", leftIndexFinger,
                {.label = "Left Index Finger", .category = "Skeleton"});
        v.field("left-pinky-finger", leftPinkyFinger,
                {.label = "Left Pinky Finger", .category = "Skeleton"});
        v.field("hidden-joint", hiddenJoints,
                {.label = "First-Person Hidden Joints",
                 .tooltip = "Joints scaled to nothing in first person.",
                 .category = "Skeleton"});
        v.field("camera-offset", cameraOffset,
                {.label = "Eye Offset (fwd, right, up)",
                 .minimum = -2,
                 .maximum = 2,
                 .category = "First Person"});
        v.field(
            "body-forward", bodyForward,
            {.label = "Body Forward (m)", .minimum = -2, .maximum = 2, .category = "First Person"});
        v.field("stance-twist", stanceTwist,
                {.label = "Stance Twist (rad)",
                 .minimum = -3.2f,
                 .maximum = 3.2f,
                 .category = "First Person"});
        v.field("right-elbow-pole", rightElbowPole,
                {.label = "Right Elbow Hint",
                 .tooltip = "Where the right elbow bends towards, from the wrist: forward, right, "
                            "up.",
                 .minimum = -3,
                 .maximum = 3,
                 .category = "First Person"});
        v.field("left-elbow-pole", leftElbowPole,
                {.label = "Left Elbow Hint",
                 .tooltip = "Where the left elbow bends towards, from the wrist: forward, right, "
                            "up.",
                 .minimum = -3,
                 .maximum = 3,
                 .category = "First Person"});
        v.field(
            "third-person-body-forward", thirdPersonBodyForward,
            {.label = "Body Forward (m)", .minimum = -2, .maximum = 2, .category = "Third Person"});
        v.field("third-person-stance-twist", thirdPersonStanceTwist,
                {.label = "Stance Twist (rad)",
                 .minimum = -3.2f,
                 .maximum = 3.2f,
                 .category = "Third Person"});
        v.field("held-weapon", heldWeapon,
                {.label = "Held Weapon",
                 .tooltip = "Weapon presentation asset (.fpsweapon) a bot holds. Empty uses the "
                            "project's Default Weapon.",
                 .extension = ".fpsweapon",
                 .category = "Held Weapon"});
        v.field("weapon-socket", weaponSocket,
                {.label = "Weapon Socket Joint",
                 .tooltip = "Skeleton joint the held weapon is attached to.",
                 .category = "Held Weapon"});
        v.field("weapon-socket-mode", weaponSocketMode,
                {.label = "Socket Orientation",
                 .tooltip = "Aim: the weapon points where the character aims. Joint: it follows "
                            "the joint's own orientation.",
                 .enumNames = weaponSocketModeNames,
                 .category = "Held Weapon"});
        v.field("weapon-socket-offset", weaponSocketOffset,
                {.label = "Socket Offset (x, y, z)",
                 .minimum = -1,
                 .maximum = 1,
                 .category = "Held Weapon"});
        v.field("weapon-socket-rotation", weaponSocketRotation,
                {.label = "Socket Rotation (deg)",
                 .minimum = -180,
                 .maximum = 180,
                 .category = "Held Weapon"});
    }
    bool operator==(const CharacterAsset &) const = default;
};

// Where the off hand travels during a reload.
enum class ReloadHandTarget : std::uint8_t { Handguard = 0, Magazine = 1, Pouch = 2 };
inline constexpr EnumName reloadHandTargetNames[]{{"handguard", 0}, {"magazine", 1}, {"pouch", 2}};

// One reload choreography key. `time` is the reload fraction (0..1); the off hand eases (smooth
// step) between consecutive targets; `tilt` scales the rifle's reload tilt (drop, muzzle down,
// yaw, roll) and is interpolated with a Catmull-Rom spline through the keys.
struct ReloadKeyframe {
    float time = 0;
    ReloadHandTarget target = ReloadHandTarget::Handguard;
    float tilt = 0;

    template <typename V> void visit(V &v) {
        v.field("time", time, {.label = "Time", .minimum = 0, .maximum = 1});
        v.field("target", target, {.label = "Hand Target", .enumNames = reloadHandTargetNames});
        v.field("tilt", tilt, {.label = "Rifle Tilt", .minimum = 0, .maximum = 2});
    }
    bool operator==(const ReloadKeyframe &) const = default;
};

struct WeaponPresentationAsset {
    std::string name = "M4 Rifle";
    std::string mesh = "third-party/quaternius-guns/AssaultRifle2_1.glb";
    std::string texture = "third-party/quaternius-guns/AssaultRifle2_1-palette.png";
    Float3 size{.05696551f, .29444068f, .85f}; // authored extents (m); 0 = the mesh's own size
    // Mesh-space sockets (metres from the model centre).
    Float3 gripSocket{0, -.03f, -.165f};       // right palm on the pistol grip
    Float3 handguardSocket{0, .03f, .17f};     // left palm under the handguard
    Float3 magazineSocket{0, -.11f, 0};        // magazine well (reload)
    Float3 muzzleSocket{0, .076f, .43f};       // barrel tip
    Float3 ejectionSocket{-.03f, .055f, .05f}; // ejection port (shell casings spawn here)
    // First-person hold pose in camera space (forward, right, up) plus extra aim rotation.
    Float3 holdOffset{.50f, .10f, -.14f};
    float holdRoll = 0;
    float holdMuzzlePitch = 0; // radians, positive raises the muzzle
    float holdMuzzleYaw = 0;   // radians, positive turns the muzzle camera-left
    // Hands (mesh space): the wrist sits `palmToWrist` behind the palm along the knuckle direction.
    float palmToWrist = .075f;
    Float3 rightWristOffset{-.035f, 0, 0};
    Float3 leftWristOffset{0, -.03f, 0};
    Float3 rightKnuckles{0, -.8f, .55f};
    Float3 rightAcross{0, .8f, .55f};
    Float3 leftKnuckles{-.85f, .3f, 0};
    Float3 leftAcross{0, 0, 1};
    Float3 reloadLeftKnuckles{0, -.4f, .6f};
    // Sway / breathing
    float breatheRate = 1.7f;   // rad/s
    float breatheLift = .0025f; // m
    float breathePitch = .004f; // rad
    // Walk bob
    float bobRateIdle = 1.1f; // cycles/s standing
    float bobRateMove = .9f;  // extra cycles/s at full speed
    float bobSpeed = 4;       // m/s at which the bob is full
    float bobSway = .010f;    // m sideways
    float bobBounce = .012f;  // m vertical
    float bobYaw = .9f;       // muzzle yaw per metre of sway
    // Landing
    float landingDip = .03f;
    float landingRecovery = 4;
    // Sprint pose
    float sprintThreshold = 4.5f; // m/s above which the rifle lowers
    float sprintBlendRate = 6;
    float sprintBack = .03f;
    float sprintShift = .05f;
    float sprintDrop = .045f;
    float sprintMuzzleDown = .30f;
    float sprintYaw = .55f;
    float sprintRoll = .25f;
    // Recoil spring (visual) and camera kick
    float recoilStiffness = 260;
    float recoilDamping = 22;
    FloatRange recoilKick{9, 9}; // spring impulse per shot
    float recoilBack = .055f;
    float recoilLift = .09f;
    FloatRange cameraKick{.011f, .011f}; // radians added per shot
    float cameraKickLimit = .06f;
    float cameraKickRecovery = .30f; // radians per second
    // Reload
    float reloadDrop = .035f;
    float reloadMuzzleDown = .25f;
    float reloadYaw = .12f;
    float reloadRoll = .45f;
    Float3 reloadPouchOffset{0, -.12f, -.35f}; // pouch relative to the magazine (fwd, right, up)
    std::vector<ReloadKeyframe> reload{{0, ReloadHandTarget::Handguard, 0},
                                       {.25f, ReloadHandTarget::Magazine, .70710678f},
                                       {.5f, ReloadHandTarget::Pouch, 1},
                                       {.75f, ReloadHandTarget::Magazine, .70710678f},
                                       {1, ReloadHandTarget::Handguard, 0}};

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("mesh", mesh, {.label = "Mesh", .extension = "mesh", .category = "Model"});
        v.field("texture", texture,
                {.label = "Texture", .extension = "image", .category = "Model"});
        v.field("size", size,
                {.label = "Size (m)",
                 .tooltip = "Authored extents; 0 uses the mesh's own size.",
                 .minimum = 0,
                 .maximum = 10,
                 .category = "Model"});
        v.field("grip-socket", gripSocket,
                {.label = "Grip", .minimum = -5, .maximum = 5, .category = "Sockets"});
        v.field("handguard-socket", handguardSocket,
                {.label = "Handguard", .minimum = -5, .maximum = 5, .category = "Sockets"});
        v.field("magazine-socket", magazineSocket,
                {.label = "Magazine", .minimum = -5, .maximum = 5, .category = "Sockets"});
        v.field("muzzle-socket", muzzleSocket,
                {.label = "Muzzle", .minimum = -5, .maximum = 5, .category = "Sockets"});
        v.field("ejection-socket", ejectionSocket,
                {.label = "Ejection Port", .minimum = -5, .maximum = 5, .category = "Sockets"});
        v.field("hold-offset", holdOffset,
                {.label = "Hold Offset (fwd, right, up)",
                 .minimum = -3,
                 .maximum = 3,
                 .category = "First Person Hold"});
        v.field("hold-roll", holdRoll,
                {.label = "Roll (rad)",
                 .minimum = -3.2f,
                 .maximum = 3.2f,
                 .category = "First Person Hold"});
        v.field("hold-muzzle-pitch", holdMuzzlePitch,
                {.label = "Muzzle Pitch (rad)",
                 .minimum = -1.6f,
                 .maximum = 1.6f,
                 .category = "First Person Hold"});
        v.field("hold-muzzle-yaw", holdMuzzleYaw,
                {.label = "Muzzle Yaw (rad)",
                 .minimum = -1.6f,
                 .maximum = 1.6f,
                 .category = "First Person Hold"});
        v.field("palm-to-wrist", palmToWrist,
                {.label = "Palm To Wrist (m)", .minimum = 0, .maximum = .5f, .category = "Hands"});
        v.field("right-wrist-offset", rightWristOffset,
                {.label = "Right Wrist Offset", .minimum = -1, .maximum = 1, .category = "Hands"});
        v.field("left-wrist-offset", leftWristOffset,
                {.label = "Left Wrist Offset", .minimum = -1, .maximum = 1, .category = "Hands"});
        v.field(
            "right-knuckles", rightKnuckles,
            {.label = "Right Knuckle Direction", .minimum = -1, .maximum = 1, .category = "Hands"});
        v.field(
            "right-across", rightAcross,
            {.label = "Right Across-Knuckles", .minimum = -1, .maximum = 1, .category = "Hands"});
        v.field(
            "left-knuckles", leftKnuckles,
            {.label = "Left Knuckle Direction", .minimum = -1, .maximum = 1, .category = "Hands"});
        v.field(
            "left-across", leftAcross,
            {.label = "Left Across-Knuckles", .minimum = -1, .maximum = 1, .category = "Hands"});
        v.field(
            "reload-left-knuckles", reloadLeftKnuckles,
            {.label = "Left Knuckles (Reload)", .minimum = -1, .maximum = 1, .category = "Hands"});
        v.field(
            "breathe-rate", breatheRate,
            {.label = "Breathing Rate (rad/s)", .minimum = 0, .maximum = 20, .category = "Sway"});
        v.field("breathe-lift", breatheLift,
                {.label = "Breathing Lift (m)", .minimum = 0, .maximum = .1f, .category = "Sway"});
        v.field(
            "breathe-pitch", breathePitch,
            {.label = "Breathing Pitch (rad)", .minimum = 0, .maximum = .5f, .category = "Sway"});
        v.field(
            "bob-rate-idle", bobRateIdle,
            {.label = "Bob Rate Idle (Hz)", .minimum = 0, .maximum = 10, .category = "Walk Bob"});
        v.field(
            "bob-rate-move", bobRateMove,
            {.label = "Bob Rate Extra (Hz)", .minimum = 0, .maximum = 10, .category = "Walk Bob"});
        v.field("bob-speed", bobSpeed,
                {.label = "Full Bob Speed (m/s)",
                 .minimum = .1f,
                 .maximum = 50,
                 .category = "Walk Bob"});
        v.field("bob-sway", bobSway,
                {.label = "Sideways (m)", .minimum = 0, .maximum = .2f, .category = "Walk Bob"});
        v.field("bob-bounce", bobBounce,
                {.label = "Vertical (m)", .minimum = 0, .maximum = .2f, .category = "Walk Bob"});
        v.field(
            "bob-yaw", bobYaw,
            {.label = "Muzzle Yaw Per Metre", .minimum = 0, .maximum = 10, .category = "Walk Bob"});
        v.field("landing-dip", landingDip,
                {.label = "Dip (m)", .minimum = 0, .maximum = .5f, .category = "Landing"});
        v.field("landing-recovery", landingRecovery,
                {.label = "Recovery (1/s)", .minimum = .1f, .maximum = 100, .category = "Landing"});
        v.field("sprint-threshold", sprintThreshold,
                {.label = "Sprint Pose Speed (m/s)",
                 .minimum = 0,
                 .maximum = 50,
                 .category = "Sprint Pose"});
        v.field("sprint-blend-rate", sprintBlendRate,
                {.label = "Blend Rate (1/s)",
                 .minimum = .1f,
                 .maximum = 100,
                 .category = "Sprint Pose"});
        v.field(
            "sprint-back", sprintBack,
            {.label = "Pull Back (m)", .minimum = -.5f, .maximum = .5f, .category = "Sprint Pose"});
        v.field("sprint-shift", sprintShift,
                {.label = "Shift Left (m)",
                 .minimum = -.5f,
                 .maximum = .5f,
                 .category = "Sprint Pose"});
        v.field("sprint-drop", sprintDrop,
                {.label = "Drop (m)", .minimum = -.5f, .maximum = .5f, .category = "Sprint Pose"});
        v.field("sprint-muzzle-down", sprintMuzzleDown,
                {.label = "Muzzle Down (rad)",
                 .minimum = -1.6f,
                 .maximum = 1.6f,
                 .category = "Sprint Pose"});
        v.field("sprint-yaw", sprintYaw,
                {.label = "Muzzle Yaw (rad)",
                 .minimum = -1.6f,
                 .maximum = 1.6f,
                 .category = "Sprint Pose"});
        v.field(
            "sprint-roll", sprintRoll,
            {.label = "Roll (rad)", .minimum = -3.2f, .maximum = 3.2f, .category = "Sprint Pose"});
        v.field("recoil-stiffness", recoilStiffness,
                {.label = "Spring Stiffness", .minimum = 1, .maximum = 5000, .category = "Recoil"});
        v.field("recoil-damping", recoilDamping,
                {.label = "Spring Damping", .minimum = 0, .maximum = 500, .category = "Recoil"});
        v.field("recoil-kick", recoilKick,
                {.label = "Kick Per Shot", .minimum = 0, .maximum = 100, .category = "Recoil"});
        v.field("recoil-back", recoilBack,
                {.label = "Kick Back (m)", .minimum = 0, .maximum = .5f, .category = "Recoil"});
        v.field(
            "recoil-lift", recoilLift,
            {.label = "Muzzle Lift (rad)", .minimum = 0, .maximum = 1.5f, .category = "Recoil"});
        v.field("camera-kick", cameraKick,
                {.label = "Camera Kick Per Shot (rad)",
                 .minimum = 0,
                 .maximum = .5f,
                 .category = "Recoil"});
        v.field(
            "camera-kick-limit", cameraKickLimit,
            {.label = "Camera Kick Limit (rad)", .minimum = 0, .maximum = 1, .category = "Recoil"});
        v.field("camera-kick-recovery", cameraKickRecovery,
                {.label = "Camera Recovery (rad/s)",
                 .minimum = 0,
                 .maximum = 10,
                 .category = "Recoil"});
        v.field("reload-drop", reloadDrop,
                {.label = "Tilt Drop (m)", .minimum = -.5f, .maximum = .5f, .category = "Reload"});
        v.field("reload-muzzle-down", reloadMuzzleDown,
                {.label = "Tilt Muzzle Down (rad)",
                 .minimum = -1.6f,
                 .maximum = 1.6f,
                 .category = "Reload"});
        v.field(
            "reload-yaw", reloadYaw,
            {.label = "Tilt Yaw (rad)", .minimum = -1.6f, .maximum = 1.6f, .category = "Reload"});
        v.field(
            "reload-roll", reloadRoll,
            {.label = "Tilt Roll (rad)", .minimum = -3.2f, .maximum = 3.2f, .category = "Reload"});
        v.field("reload-pouch-offset", reloadPouchOffset,
                {.label = "Pouch Offset (fwd, right, up)",
                 .tooltip = "Where the off hand fetches the new magazine, relative to the "
                            "magazine well.",
                 .minimum = -2,
                 .maximum = 2,
                 .category = "Reload"});
    }
    bool operator==(const WeaponPresentationAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
// Ammunition and projectiles (ADR 0064). Both are generic engine gameplay data: a `.fpsammo`
// names a round type and its reserve/ballistics tuning; a `.fpsprojectile` describes a simulated
// (not hitscan) round. FPS weapons are the first consumer.

inline constexpr std::uint32_t ammoFormatVersion = 1;
inline constexpr std::uint32_t projectileFormatVersion = 1;

struct AmmoAsset {
    std::string name = "5.56x45mm";
    int maxStack = 90;          // rounds in one full reserve stack (1..100000)
    float damageMultiplier = 1; // per-round damage multiplier (0.01..100)
    float penetrationDepth = 0; // metres of material a round passes through (0..10)

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("max-stack", maxStack,
                {.label = "Max Stack", .minimum = 1, .maximum = 100000, .category = "Ammo"});
        v.field(
            "damage-multiplier", damageMultiplier,
            {.label = "Damage Multiplier", .minimum = .01f, .maximum = 100, .category = "Ammo"});
        v.field("penetration-depth", penetrationDepth,
                {.label = "Penetration Depth (m)",
                 .tooltip = "Material thickness this round passes through; 0 = no penetration.",
                 .minimum = 0,
                 .maximum = 10,
                 .category = "Ammo"});
    }
    bool operator==(const AmmoAsset &) const = default;
};

// Inventory item definition (ADR 0064). Mirrors engine/gameplay/inventory.hpp ItemDefinition and
// adds an optional world representation (.fpsobj) used when the item is dropped or picked up.
inline constexpr std::uint32_t itemFormatVersion = 1;

struct ItemAsset {
    std::string name = "Item";
    int maxStack = 1;            // items per inventory slot (1..1000)
    int weaponSlot = 0;          // weapon bucket 1..9; 0 = not a weapon
    float equipSeconds = .35f;   // raise time once selected (0..10)
    float holsterSeconds = .25f; // lower time before a switch (0..10)
    std::string worldObject;     // .fpsobj spawned for drops and pickups; empty = none

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("max-stack", maxStack,
                {.label = "Max Stack", .minimum = 1, .maximum = 1000, .category = "Item"});
        v.field("weapon-slot", weaponSlot,
                {.label = "Weapon Slot",
                 .tooltip = "Weapon bucket for number keys and cycling; 0 = not a weapon.",
                 .minimum = 0,
                 .maximum = 9,
                 .category = "Item"});
        v.field("equip-seconds", equipSeconds,
                {.label = "Equip Time (s)", .minimum = 0, .maximum = 10, .category = "Timing"});
        v.field("holster-seconds", holsterSeconds,
                {.label = "Holster Time (s)", .minimum = 0, .maximum = 10, .category = "Timing"});
        v.field("world-object", worldObject,
                {.label = "World Object", .extension = ".fpsobj", .category = "Item"});
    }
    bool operator==(const ItemAsset &) const = default;
};

struct ProjectileAsset {
    std::string name = "Rifle Round";
    float speed = 420;          // initial speed (m/s, 1..10000)
    float gravityScale = 1;     // fraction of world gravity (0..4)
    float drag = 0;             // exponential drag coefficient (1/s, 0..10)
    float lifetime = 5;         // seconds before the round expires (0.01..60)
    float radius = .05f;        // collision radius for swept traces (0.001..1)
    int bounces = 0;            // surface bounces before the round is spent (0..16)
    float penetrationDepth = 0; // metres of material passed per surface (0..10)
    float damage = 25;          // direct hit damage (0..100000)
    DamageType damageType = DamageType::Bullet;
    float radialRadius = 0;   // > 0 enables radial damage on impact (0..100)
    float radialFalloff = 1;  // radial falloff exponent (0..8; 0 = constant)
    float fuse = 0;           // > 0 detonates after this many seconds (0..60)
    float impulse = 0;        // kg m/s applied to dynamic bodies at impact (0..1e6)
    std::string impactEffect; // .fpsfx spawned on impact (empty = none)
    std::string impactSound;  // .fpscue played on impact (empty = none)

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name"});
        v.field("speed", speed,
                {.label = "Speed (m/s)", .minimum = 1, .maximum = 10000, .category = "Ballistics"});
        v.field("gravity-scale", gravityScale,
                {.label = "Gravity Scale", .minimum = 0, .maximum = 4, .category = "Ballistics"});
        v.field("drag", drag,
                {.label = "Drag (1/s)", .minimum = 0, .maximum = 10, .category = "Ballistics"});
        v.field(
            "lifetime", lifetime,
            {.label = "Lifetime (s)", .minimum = .01f, .maximum = 60, .category = "Ballistics"});
        v.field("radius", radius,
                {.label = "Radius (m)", .minimum = .001f, .maximum = 1, .category = "Ballistics"});
        v.field("bounces", bounces,
                {.label = "Bounces", .minimum = 0, .maximum = 16, .category = "Ballistics"});
        v.field("penetration-depth", penetrationDepth,
                {.label = "Penetration Depth (m)",
                 .minimum = 0,
                 .maximum = 10,
                 .category = "Ballistics"});
        v.field("damage", damage,
                {.label = "Damage", .minimum = 0, .maximum = 100000, .category = "Damage"});
        v.field("damage-type", damageType,
                {.label = "Damage Type", .enumNames = damageTypeNames, .category = "Damage"});
        v.field("radial-radius", radialRadius,
                {.label = "Radial Radius (m)", .minimum = 0, .maximum = 100, .category = "Damage"});
        v.field("radial-falloff", radialFalloff,
                {.label = "Radial Falloff", .minimum = 0, .maximum = 8, .category = "Damage"});
        v.field("fuse", fuse,
                {.label = "Fuse (s)", .minimum = 0, .maximum = 60, .category = "Damage"});
        v.field(
            "impulse", impulse,
            {.label = "Impulse (kg m/s)", .minimum = 0, .maximum = 1000000, .category = "Damage"});
        v.field("impact-effect", impactEffect,
                {.label = "Impact Effect", .extension = ".fpsfx", .category = "Effects"});
        v.field("impact-sound", impactSound,
                {.label = "Impact Sound", .extension = ".fpscue", .category = "Effects"});
    }
    bool operator==(const ProjectileAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
// Runtime project settings (assets/project.fpssettings)

inline constexpr std::uint32_t projectSettingsFormatVersion = 6;
inline constexpr const char *projectSettingsFile = "project.fpssettings";

enum class ProjectAntiAliasingMethod : std::uint8_t {
    None = 0,
    Fxaa = 1,
    TaaReserved = 2,
    TsrReserved = 3,
};
inline constexpr EnumName projectAntiAliasingNames[]{{"none", 0}, {"fxaa", 1}};

struct ProjectSettingsAsset {
    std::string defaultPhysicalMaterial; // used when a collider names no material
    // Player presentation (ADR 0052): the .fpschar / .fpsweapon Play and the sandbox use; empty =
    // the engine defaults, which equal the shipped mannequin.fpschar / m4.fpsweapon.
    std::string defaultCharacter;
    std::string defaultWeapon;
    // ADR 0064 default loadout: the .fpsitem weapons Play gives the player, in order. Empty = the
    // legacy single-weapon path (the default weapon above).
    std::vector<std::string> defaultLoadout;
    // ADR 0064 damage types: the .fpsdamage multipliers Play applies per damage type.
    std::string damageTable;
    // UI (ADR 0055): the TrueType font the game UI draws with (empty = built-in bitmap font) and
    // the graph that acts as the game mode / player controller: it receives BeginPlay and the
    // input actions as `Input.<action>.Pressed` events and creates the HUD and menus.
    std::string defaultFont;
    // UI style (.fpsuistyle) applied to Buttons that name no style (ADR 0063, part 8); empty =
    // none.
    std::string defaultUiStyle;
    std::string gameModeGraph;
    std::string defaultGameMode; // .fpsgamemode; empty preserves the legacy game-mode graph path
    ProjectAntiAliasingMethod antiAliasingMethod = ProjectAntiAliasingMethod::Fxaa;
    // True in memory when loaded from v1/v2, allowing the active legacy scene's FXAA flag to seed
    // this setting. Not serialized; an explicit save writes the selected method in v3.
    bool antiAliasingMethodMigrated = false;
    int maxTracers = 12;
    int maxFlashParts = 6;
    int maxParticles = 288;
    int maxDecals = 64;
    int debrisBudget = 256;    // live destruction fragments in the whole level
    int maxPendingSounds = 64; // delayed cue queue (casings, impacts)
    int maxEffectLights = 8;   // transient effect lights alive at once (ADR 0050)
    // Local light shadows (ADR 0051): at most this many Point/Spot lights per frame get a shadow
    // map, the most important first; the rest fall back to unshadowed. A Spot costs one layer of
    // the shadow array, a Point six (cube faces); lights that do not fit in the layers fall back.
    int maxShadowedLights = 8;
    int shadowResolution = 512; // texels per shadow map side
    int shadowLayers = 24;      // 2D array layers allocated for local light shadows

    template <typename V> void visit(V &v) {
        v.field("default-physical-material", defaultPhysicalMaterial,
                {.label = "Default Physical Material", .extension = ".fpsphysmat"});
        v.field("default-character", defaultCharacter,
                {.label = "Default Character",
                 .tooltip = "Character asset (.fpschar) the player uses in Play.",
                 .extension = ".fpschar",
                 .category = "Player"});
        v.field("default-weapon", defaultWeapon,
                {.label = "Default Weapon",
                 .tooltip = "Weapon presentation asset (.fpsweapon) the player holds in Play.",
                 .extension = ".fpsweapon",
                 .category = "Player"});
        v.field("loadout-item", defaultLoadout,
                {.label = "Default Loadout",
                 .tooltip = "Weapon items (.fpsitem) the player carries in Play, in order. Empty "
                            "uses the single default weapon.",
                 .extension = ".fpsitem",
                 .category = "Player"});
        v.field("damage-table", damageTable,
                {.label = "Damage Table",
                 .tooltip = "Damage type multipliers (.fpsdamage) for targets and the player.",
                 .extension = ".fpsdamage",
                 .category = "Gameplay"});
        v.field("default-font", defaultFont,
                {.label = "Default Font",
                 .tooltip = "Font (.ttf, .otf) or family (.fpsfont) the game UI draws with.",
                 .extension = "font",
                 .category = "UI"});
        v.field("default-ui-style", defaultUiStyle,
                {.label = "Default UI Style",
                 .tooltip = "UI style (.fpsuistyle) for Buttons that name no style.",
                 .extension = ".fpsuistyle",
                 .category = "UI"});
        v.field("game-mode-graph", gameModeGraph,
                {.label = "Game Mode Graph",
                 .tooltip = "Graph (.fpsgraph) that creates the HUD and menus and handles input "
                            "actions such as Pause.",
                 .extension = ".fpsgraph",
                 .category = "UI"});
        v.field("default-game-mode", defaultGameMode,
                {.label = "Default Game Mode",
                 .tooltip = "Game Mode asset used when a level has no override.",
                 .extension = ".fpsgamemode",
                 .category = "Gameplay"});
        v.field(
            "anti-aliasing-method", antiAliasingMethod,
            {.label = "Anti-Aliasing Method",
             .tooltip = "Project rendering method. TAA and TSR are reserved for future support.",
             .enumNames = projectAntiAliasingNames,
             .category = "Rendering"});
        v.field("max-tracers", maxTracers,
                {.label = "Max Tracers", .minimum = 0, .maximum = 256, .category = "FX Pools"});
        v.field("max-flash-parts", maxFlashParts,
                {.label = "Max Flash Parts", .minimum = 0, .maximum = 64, .category = "FX Pools"});
        v.field("max-particles", maxParticles,
                {.label = "Max Particles", .minimum = 0, .maximum = 4096, .category = "FX Pools"});
        v.field("max-decals", maxDecals,
                {.label = "Max Decals", .minimum = 0, .maximum = 1024, .category = "FX Pools"});
        v.field("max-effect-lights", maxEffectLights,
                {.label = "Max Effect Lights",
                 .tooltip = "Transient effect lights (muzzle flash, explosions) alive at once.",
                 .minimum = 0,
                 .maximum = 64,
                 .category = "FX Pools"});
        v.field("max-shadowed-lights", maxShadowedLights,
                {.label = "Max Shadowed Lights",
                 .tooltip = "Point/Spot lights with Cast Shadows that get a shadow map per frame "
                            "(most important first); the rest are lit without shadows.",
                 .minimum = 0,
                 .maximum = 16,
                 .category = "Lighting"});
        v.field("shadow-resolution", shadowResolution,
                {.label = "Shadow Resolution",
                 .tooltip = "Texels per side of each Point/Spot shadow map (256..2048).",
                 .minimum = 256,
                 .maximum = 2048,
                 .category = "Lighting"});
        v.field("shadow-layers", shadowLayers,
                {.label = "Shadow Layers",
                 .tooltip = "Shadow map slots: a Spot light uses 1, a Point light 6 (cube faces).",
                 .minimum = 0,
                 .maximum = 48,
                 .category = "Lighting"});
        v.field(
            "debris-budget", debrisBudget,
            {.label = "Debris Budget", .minimum = 0, .maximum = 900, .category = "Destruction"});
        v.field(
            "max-pending-sounds", maxPendingSounds,
            {.label = "Delayed Sound Queue", .minimum = 1, .maximum = 1024, .category = "Audio"});
    }
    bool operator==(const ProjectSettingsAsset &other) const {
        return defaultPhysicalMaterial == other.defaultPhysicalMaterial &&
               defaultCharacter == other.defaultCharacter && defaultWeapon == other.defaultWeapon &&
               defaultLoadout == other.defaultLoadout && damageTable == other.damageTable &&
               defaultFont == other.defaultFont && defaultUiStyle == other.defaultUiStyle &&
               gameModeGraph == other.gameModeGraph && defaultGameMode == other.defaultGameMode &&
               antiAliasingMethod == other.antiAliasingMethod && maxTracers == other.maxTracers &&
               maxFlashParts == other.maxFlashParts && maxParticles == other.maxParticles &&
               maxDecals == other.maxDecals && debrisBudget == other.debrisBudget &&
               maxPendingSounds == other.maxPendingSounds &&
               maxEffectLights == other.maxEffectLights &&
               maxShadowedLights == other.maxShadowedLights &&
               shadowResolution == other.shadowResolution && shadowLayers == other.shadowLayers;
    }
};

// Resolves legacy per-level AA only while the Project Settings asset itself is migrating.
ProjectAntiAliasingMethod
effectiveProjectAntiAliasingMethod(const ProjectSettingsAsset &settings,
                                   std::optional<bool> legacySceneFxaa) noexcept;

inline constexpr std::uint32_t movementTuningFormatVersion = 1;
struct MovementTuningAsset {
    std::string name = "Default Character Movement";
    float walkSpeed = 4;
    float sprintSpeed = 8;
    float acceleration = 0; // zero means direct velocity control, matching the starter FPS
    float deceleration = 0;
    float jumpSpeed = 5;
    float gravity = 9.81f;
    float airControl = 1;
    float stepHeight = .15f;
    float maxSlopeDegrees = 45;
    float flySpeed = 8;
    float swimSpeed = 3;

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name", .category = "General"});
        v.field("walk-speed", walkSpeed,
                {.label = "Walk Speed (m/s)", .minimum = .1f, .maximum = 50, .category = "Ground"});
        v.field(
            "sprint-speed", sprintSpeed,
            {.label = "Sprint Speed (m/s)", .minimum = .1f, .maximum = 100, .category = "Ground"});
        v.field(
            "acceleration", acceleration,
            {.label = "Acceleration (m/s2)", .minimum = 0, .maximum = 500, .category = "Ground"});
        v.field(
            "deceleration", deceleration,
            {.label = "Deceleration (m/s2)", .minimum = 0, .maximum = 500, .category = "Ground"});
        v.field("jump-speed", jumpSpeed,
                {.label = "Jump Speed (m/s)", .minimum = 1, .maximum = 50, .category = "Vertical"});
        v.field("gravity", gravity,
                {.label = "Gravity (m/s2)", .minimum = 0, .maximum = 100, .category = "Vertical"});
        v.field("air-control", airControl,
                {.label = "Air Control", .minimum = 0, .maximum = 1, .category = "Air"});
        v.field("step-height", stepHeight,
                {.label = "Step Height (m)", .minimum = 0, .maximum = 1, .category = "Ground"});
        v.field("max-slope-degrees", maxSlopeDegrees,
                {.label = "Maximum Slope (degrees)",
                 .minimum = 0,
                 .maximum = 89,
                 .category = "Ground"});
        v.field("fly-speed", flySpeed,
                {.label = "Fly Speed (m/s)",
                 .minimum = .1f,
                 .maximum = 100,
                 .category = "Alternate Modes"});
        v.field("swim-speed", swimSpeed,
                {.label = "Swim Speed (m/s)",
                 .minimum = .1f,
                 .maximum = 50,
                 .category = "Alternate Modes"});
    }
    bool operator==(const MovementTuningAsset &) const = default;
};

enum class ControllerClass : std::uint8_t { Player = 0, AI = 1 };
inline constexpr EnumName controllerClassNames[]{{"player", 0}, {"ai", 1}};
inline constexpr std::uint32_t gameModeFormatVersion = 7;
// AI opponents a mode fills in Play (ADR 0065). Zero keeps the legacy starter bot behaviour.
inline constexpr int maximumBotSlots = 8;
// Respawn timing (ADR 0065). individual: a defeated player respawns after respawn-delay. wave: a
// team's dead players respawn together every respawn-wave-seconds while the round is in progress.
enum class RespawnMode : std::uint8_t { Individual = 0, Wave = 1 };
inline constexpr EnumName respawnModeNames[]{{"individual", 0}, {"wave", 1}};
// Match flow (ADR 0065). most-score ends a round at its time limit with the highest score;
// last-team-standing ends it as soon as one team (or one free-for-all player) is left alive.
enum class MatchWinCondition : std::uint8_t { MostScore = 0, LastTeamStanding = 1 };
inline constexpr EnumName matchWinConditionNames[]{{"most-score", 0}, {"last-team-standing", 1}};
inline constexpr int maximumMatchRounds = 100;
inline constexpr std::size_t maximumGameTeams = 8;
inline constexpr int maximumTeamPlayers = 64;
// A team is one repeated `team` record in .fpsgamemode (ADR 0065). Its position in the list is its
// team id, used by PlayerState, PlayerStart team tags and friendly-fire checks.
struct GameTeamAsset {
    std::string name = "Team";
    Color colour{1, 1, 1, 1};
    int maxPlayers = 0; // 0 = unlimited
    bool friendlyFire = false;
    bool operator==(const GameTeamAsset &) const = default;
};
// Death flow (ADR 0067). A defeated player sees the death screen; `Auto` respawns when the delay
// ends, `Manual` waits for the respawn action once the delay has passed. The camera either stays
// where the player fell or orbits the player's killer.
enum class RespawnTrigger : std::uint8_t { Auto = 0, Manual = 1 };
inline constexpr EnumName respawnTriggerNames[]{{"auto", 0}, {"manual", 1}};
enum class DeathCameraMode : std::uint8_t { Still = 0, OrbitKiller = 1 };
inline constexpr EnumName deathCameraModeNames[]{{"still", 0}, {"orbit-killer", 1}};

struct GameModeAsset {
    std::string name = "Game Mode";
    std::string defaultPawn; // required .fpsobj
    ControllerClass defaultController = ControllerClass::Player;
    std::string hudWidget; // optional .fpsui
    CameraMode cameraMode = CameraMode::FirstPerson;
    bool respawnEnabled = false;
    float respawnDelay = 3;
    int maximumRespawns = 0; // -1 = unlimited when respawn is enabled
    // Team rules (ADR 0065). An empty list is free-for-all: every player is team 0 and scores
    // individually. Teams are serialized as repeated `team` records, not visit() fields.
    std::vector<GameTeamAsset> teams;
    int killScore = 1; // score added to the killer per kill; assists add none
    // Match flow (ADR 0065). A round lasts roundSeconds (0 = no limit); the match ends after
    // roundCount rounds or when a score reaches scoreLimit (0 = no score limit).
    float warmupSeconds = 0;
    int roundCount = 1;
    float roundSeconds = 0;
    float roundEndSeconds = 5;
    int scoreLimit = 0;
    MatchWinCondition winCondition = MatchWinCondition::MostScore;
    RespawnMode respawnMode = RespawnMode::Individual;
    float respawnWaveSeconds = 10;
    float spawnProtectionSeconds = 0; // invulnerable time after each spawn; 0 = none
    int botSlots = 0; // AI bots in Play; they shoot the player and obey team friendly fire
    // AI (issue #78): the behavior tree / blackboard the AI controller runs when this game mode
    // uses an AI default controller. Empty = no authored tree (the AI does nothing).
    std::string defaultBehaviorTree; // optional .fpsbt
    std::string defaultBlackboard;   // optional .fpsbb
    // Death flow (ADR 0067). An empty `deathScreenWidget` shows no screen (the flow still runs).
    RespawnTrigger respawnTrigger = RespawnTrigger::Auto;
    std::string deathScreenWidget; // optional .fpsui shown while the player is defeated
    float deathFadeSeconds = 1;    // fade to black after the defeat, and back after the respawn
    DeathCameraMode deathCamera = DeathCameraMode::Still;
    float deathCameraDistance = 4;    // orbit radius around the killer (m)
    float deathCameraOrbitSpeed = 30; // orbit speed (degrees per second)

    template <typename V> void visit(V &v) {
        v.field("name", name, {.label = "Name", .category = "General"});
        v.field("default-pawn", defaultPawn,
                {.label = "Default Pawn Blueprint", .extension = ".fpsobj", .category = "Classes"});
        v.field("default-controller", defaultController,
                {.label = "Default Controller",
                 .enumNames = controllerClassNames,
                 .category = "Classes"});
        v.field("hud-widget", hudWidget,
                {.label = "HUD Widget", .extension = ".fpsui", .category = "Classes"});
        v.field("camera-mode", cameraMode,
                {.label = "Camera Mode", .enumNames = cameraModeNames, .category = "Camera"});
        v.field("respawn-enabled", respawnEnabled,
                {.label = "Enable Respawn", .category = "Respawn"});
        v.field(
            "respawn-delay", respawnDelay,
            {.label = "Respawn Delay (s)", .minimum = 0, .maximum = 3600, .category = "Respawn"});
        v.field(
            "maximum-respawns", maximumRespawns,
            {.label = "Maximum Respawns", .minimum = -1, .maximum = 100000, .category = "Respawn"});
        v.field("warmup-seconds", warmupSeconds,
                {.label = "Warmup (s)", .minimum = 0, .maximum = 600, .category = "Match"});
        v.field(
            "round-count", roundCount,
            {.label = "Rounds", .minimum = 1, .maximum = maximumMatchRounds, .category = "Match"});
        v.field("round-seconds", roundSeconds,
                {.label = "Round Time Limit (s)",
                 .tooltip = "0 = no time limit; the round then ends only by win condition.",
                 .minimum = 0,
                 .maximum = 3600,
                 .category = "Match"});
        v.field("round-end-seconds", roundEndSeconds,
                {.label = "Round End Delay (s)", .minimum = 0, .maximum = 60, .category = "Match"});
        v.field("score-limit", scoreLimit,
                {.label = "Score Limit",
                 .tooltip = "0 = no score limit. Reaching it ends the match.",
                 .minimum = 0,
                 .maximum = 100000,
                 .category = "Match"});
        v.field("respawn-trigger", respawnTrigger,
                {.label = "Respawn Trigger",
                 .tooltip = "Auto respawns when the delay ends; Manual waits for the respawn "
                            "action (F or the gamepad North button) after the delay.",
                 .enumNames = respawnTriggerNames,
                 .category = "Respawn"});
        v.field("death-screen-widget", deathScreenWidget,
                {.label = "Death Screen Widget",
                 .tooltip = "Widget (.fpsui) shown while the player is defeated. It reads "
                            "Death.Visible, Death.Fade, Death.KilledBy, Death.Seconds, "
                            "Death.Countdown and Death.Manual.",
                 .extension = ".fpsui",
                 .category = "Respawn"});
        v.field("death-fade-seconds", deathFadeSeconds,
                {.label = "Death Fade (s)", .minimum = 0, .maximum = 30, .category = "Respawn"});
        v.field("death-camera", deathCamera,
                {.label = "Death Camera",
                 .tooltip = "Still keeps the camera where the player fell; Orbit Killer circles "
                            "the player's killer.",
                 .enumNames = deathCameraModeNames,
                 .category = "Respawn"});
        v.field("death-camera-distance", deathCameraDistance,
                {.label = "Death Orbit Distance (m)",
                 .minimum = .5f,
                 .maximum = 30,
                 .category = "Respawn"});
        v.field("death-camera-orbit-speed", deathCameraOrbitSpeed,
                {.label = "Death Orbit Speed (deg/s)",
                 .minimum = -360,
                 .maximum = 360,
                 .category = "Respawn"});
        v.field("respawn-mode", respawnMode,
                {.label = "Respawn Mode", .enumNames = respawnModeNames, .category = "Respawn"});
        v.field("respawn-wave-seconds", respawnWaveSeconds,
                {.label = "Wave Interval (s)",
                 .tooltip = "Used by wave respawn; the team respawns together on each wave.",
                 .minimum = 0,
                 .maximum = 300,
                 .category = "Respawn"});
        v.field(
            "spawn-protection-seconds", spawnProtectionSeconds,
            {.label = "Spawn Protection (s)", .minimum = 0, .maximum = 30, .category = "Respawn"});
        v.field("bot-slots", botSlots,
                {.label = "Bot Slots",
                 .tooltip = "AI bots that fight the player in Play.",
                 .minimum = 0,
                 .maximum = maximumBotSlots,
                 .category = "Match"});
        v.field(
            "win-condition", winCondition,
            {.label = "Win Condition", .enumNames = matchWinConditionNames, .category = "Match"});
        v.field(
            "kill-score", killScore,
            {.label = "Kill Score",
             .tooltip = "Score added to the killer. Teams (team records) are listed in the file.",
             .minimum = 0,
             .maximum = 1000,
             .category = "Scoring"});
        v.field("default-behavior-tree", defaultBehaviorTree,
                {.label = "Default Behavior Tree",
                 .tooltip = "Behavior tree (.fpsbt) the AI controller runs.",
                 .extension = ".fpsbt",
                 .category = "AI"});
        v.field("default-blackboard", defaultBlackboard,
                {.label = "Default Blackboard",
                 .tooltip = "Blackboard (.fpsbb) the AI controller instantiates.",
                 .extension = ".fpsbb",
                 .category = "AI"});
    }
    bool operator==(const GameModeAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
// Damage types (ADR 0064). Per-type multipliers over scene::DamageType: `target` scales the damage
// a damageable target takes from that type and `player` the damage the player takes. Index =
// DamageType value. Every multiplier defaults to 1, so a missing table changes nothing.
inline constexpr std::uint32_t damageTableFormatVersion = 1;
inline constexpr std::size_t damageTypeCount = static_cast<std::size_t>(DamageType::Count);

struct DamageTableAsset {
    std::array<float, damageTypeCount> targetScale{1, 1, 1, 1, 1};
    std::array<float, damageTypeCount> playerScale{1, 1, 1, 1, 1};
    bool operator==(const DamageTableAsset &) const = default;
};

// Text IO. parse* throw std::runtime_error naming the field; serialize* validate first and
// throw std::invalid_argument for out-of-range data. Documents migrate through
// migrateVersionedDocument before parsing.

PhysicalMaterialAsset parsePhysicalMaterial(std::string_view text);
std::string serializePhysicalMaterial(const PhysicalMaterialAsset &asset);
SoundCueAsset parseSoundCue(std::string_view text);
std::string serializeSoundCue(const SoundCueAsset &asset);
EffectAsset parseEffect(std::string_view text);
std::string serializeEffect(const EffectAsset &asset);
DestructionPresetAsset parseDestructionPreset(std::string_view text);
std::string serializeDestructionPreset(const DestructionPresetAsset &asset);
CharacterAsset parseCharacter(std::string_view text);
std::string serializeCharacter(const CharacterAsset &asset);
WeaponPresentationAsset parseWeaponPresentation(std::string_view text);
std::string serializeWeaponPresentation(const WeaponPresentationAsset &asset);
AmmoAsset parseAmmo(std::string_view text);
ItemAsset parseItem(std::string_view text);
std::string serializeItem(const ItemAsset &asset);
std::string serializeAmmo(const AmmoAsset &asset);
DamageTableAsset parseDamageTable(std::string_view text);
std::string serializeDamageTable(const DamageTableAsset &asset);
std::vector<std::string> validate(const DamageTableAsset &asset);
ProjectileAsset parseProjectile(std::string_view text);
std::string serializeProjectile(const ProjectileAsset &asset);
ProjectSettingsAsset parseProjectSettings(std::string_view text);
std::string serializeProjectSettings(const ProjectSettingsAsset &asset);
MovementTuningAsset parseMovementTuning(std::string_view text);
std::string serializeMovementTuning(const MovementTuningAsset &asset);
GameModeAsset parseGameMode(std::string_view text);
std::string serializeGameMode(const GameModeAsset &asset);

std::vector<std::string> validate(const PhysicalMaterialAsset &asset);
std::vector<std::string> validate(const SoundCueAsset &asset);
std::vector<std::string> validate(const EffectAsset &asset);
std::vector<std::string> validate(const DestructionPresetAsset &asset);
std::vector<std::string> validate(const CharacterAsset &asset);
std::vector<std::string> validate(const WeaponPresentationAsset &asset);
std::vector<std::string> validate(const AmmoAsset &asset);
std::vector<std::string> validate(const ItemAsset &asset);
std::vector<std::string> validate(const ProjectileAsset &asset);
std::vector<std::string> validate(const ProjectSettingsAsset &asset);
std::vector<std::string> validate(const MovementTuningAsset &asset);
std::vector<std::string> validate(const GameModeAsset &asset);

// Every non-empty resource reference (path, extension) an asset names.
std::vector<std::pair<std::string, std::string>> references(const PhysicalMaterialAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const EffectAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const DestructionPresetAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const SoundCueAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const CharacterAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const WeaponPresentationAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const AmmoAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const ItemAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const ProjectileAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const ProjectSettingsAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const GameModeAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const MovementTuningAsset &asset);

// Atomic temp-file + rename save shared by every gameplay asset writer.
void saveTextAsset(const std::filesystem::path &path, const std::string &contents);
std::string readTextAsset(const std::filesystem::path &path);

// Legacy mappings used by the .fpsobj v3 / scene v14 migrations: retired numeric surface ids
// (1 concrete, 2 wood, 3 metal, 4 flesh, 5 glass) and ADR 0047 destructible materials (0 glass,
// 1 wood, 2 concrete, 3 metal, 4 custom) map to these project-relative asset paths.
std::string legacySurfaceMaterialPath(std::uint32_t surfaceId);
std::string legacyDestructionPresetPath(int material);
float legacyDestructionHealth(int material);

} // namespace fps::scene
