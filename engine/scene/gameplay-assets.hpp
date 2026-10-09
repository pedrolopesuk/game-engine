#pragma once

// Data-driven gameplay content assets (ADR 0048): Physical Materials (.fpsphysmat), Effects
// (.fpsfx), Sound Cues (.fpscue), Destruction Presets (.fpsdestruct) and the runtime Project
// Settings (project.fpssettings). Every type is a versioned text document whose fields are
// declared once through `visit` (asset-schema.hpp); parse/serialize/validate are shared.

#include "engine/scene/asset-schema.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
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
// Runtime project settings (assets/project.fpssettings)

inline constexpr std::uint32_t projectSettingsFormatVersion = 1;
inline constexpr const char *projectSettingsFile = "project.fpssettings";

struct ProjectSettingsAsset {
    std::string defaultPhysicalMaterial; // used when a collider names no material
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
    bool operator==(const ProjectSettingsAsset &) const = default;
};

// ---------------------------------------------------------------------------------------------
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
ProjectSettingsAsset parseProjectSettings(std::string_view text);
std::string serializeProjectSettings(const ProjectSettingsAsset &asset);

std::vector<std::string> validate(const PhysicalMaterialAsset &asset);
std::vector<std::string> validate(const SoundCueAsset &asset);
std::vector<std::string> validate(const EffectAsset &asset);
std::vector<std::string> validate(const DestructionPresetAsset &asset);
std::vector<std::string> validate(const ProjectSettingsAsset &asset);

// Every non-empty resource reference (path, extension) an asset names.
std::vector<std::pair<std::string, std::string>> references(const PhysicalMaterialAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const EffectAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const DestructionPresetAsset &asset);
std::vector<std::pair<std::string, std::string>> references(const SoundCueAsset &asset);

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
