#pragma once

// Engine scalability (ADR 0053), modelled on Unreal's Engine Scalability Settings: a preset
// (Low, Medium, High, Epic, Cinematic) is eight per-group quality levels, and each group level
// resolves to concrete renderer/gameplay parameters. High is the baseline that reproduces the
// project's own settings (project.fpssettings); Low trades quality for cost, Epic/Cinematic add.
// Pure data and mapping: no Vulkan, no I/O (see video-settings.hpp for the user settings file).

#include "engine/renderer/post-process.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fps::renderer {

// sg.*Quality values 0..4, in Unreal's order.
enum class QualityLevel : std::uint8_t { Low = 0, Medium, High, Epic, Cinematic };
inline constexpr unsigned qualityLevelCount = 5;

enum class ScalabilityGroup : std::uint8_t {
    ViewDistance = 0,
    AntiAliasing,
    PostProcessing,
    Shadows,
    Reflections,
    Effects,
    Textures,
    GlobalIllumination
};
inline constexpr unsigned scalabilityGroupCount = 8;

std::string_view qualityLevelName(QualityLevel level) noexcept;                // "Low".."Cinematic"
std::string_view scalabilityGroupLabel(ScalabilityGroup group) noexcept;       // "View Distance"
std::string_view scalabilityGroupConsoleName(ScalabilityGroup group) noexcept; // "sg.ShadowQuality"
std::string_view scalabilityGroupKey(ScalabilityGroup group) noexcept; // file key, "shadows"

// The eight group levels. `custom` presets are simply mixed levels.
struct ScalabilitySettings {
    std::array<QualityLevel, scalabilityGroupCount> levels{};
    QualityLevel &operator[](ScalabilityGroup group) {
        return levels[static_cast<std::size_t>(group)];
    }
    QualityLevel operator[](ScalabilityGroup group) const {
        return levels[static_cast<std::size_t>(group)];
    }
    bool operator==(const ScalabilitySettings &) const = default;
};

// Every group at `level` (Unreal's `scalability <level>` command).
ScalabilitySettings scalabilityPreset(QualityLevel level) noexcept;
// The preset all groups agree on, or nullopt when the levels are mixed ("Custom").
std::optional<QualityLevel> matchingPreset(const ScalabilitySettings &settings) noexcept;
// Default quality of a new installation: High.
inline constexpr QualityLevel defaultQualityLevel = QualityLevel::High;

// Anti-aliasing slot. TAA is reserved: it is not selectable yet and resolves to FXAA.
enum class AntiAliasingMethod : std::uint8_t { Off = 0, Fxaa = 1, TemporalReserved = 2 };
// Post-processing tiers: Basic = exposure/tonemap only, Standard adds contrast and saturation,
// Full adds the vignette.
enum class PostProcessTier : std::uint8_t { Basic = 0, Standard = 1, Full = 2 };
// Reflection slot. ScreenSpace and Lumen are reserved for later; only Off and SkyOnly exist.
enum class ReflectionMode : std::uint8_t { Off = 0, SkyOnly = 1, ScreenSpaceReserved = 2 };
// Global illumination slot. Off = a flat ambient term (no hemisphere gradient), Ambient =
// the hemispheric Sky Light ambient. Screen-space GI and Lumen are reserved.
enum class GlobalIlluminationMode : std::uint8_t { Off = 0, Ambient = 1, ScreenSpaceReserved = 2 };

// What one scalability setting selects. `shadowDistanceScale`, `localShadowLightScale` and
// `localShadowResolutionScale` multiply the light's own/project values (High = 1).
struct ResolvedQuality {
    // View Distance: camera far plane scale; scenery beyond the scaled distance is not drawn.
    float viewDistanceScale = 1;
    AntiAliasingMethod antiAliasing = AntiAliasingMethod::Fxaa;
    PostProcessTier postProcess = PostProcessTier::Full;
    // Shadows: sun cascades cap and map resolution, sun distance scale, PCF filter radius in
    // texels (1 = 3x3, 2 = 5x5) and the Point/Spot budget scales.
    unsigned maxCascades = 3;
    unsigned sunShadowResolution = 2048;
    float shadowDistanceScale = 1;
    unsigned pcfRadius = 2;
    float localShadowLightScale = 1;
    float localShadowResolutionScale = 1;
    ReflectionMode reflections = ReflectionMode::SkyOnly;
    // Reflections: texels per side of the prefiltered sky reflection cube (ADR 0054); a power of
    // two in 4..1024.
    unsigned reflectionCaptureSize = 64;
    // Effects: scale of the project's FX pools (tracers, particles, decals, effect lights).
    float effectPoolScale = 1;
    // Textures: imported bitmaps larger than this (per side) upload at a reduced size.
    unsigned maxTextureSize = 2048;
    // Textures: anisotropic filtering samples (1 = trilinear only); a power of two, clamped to
    // the GPU limit by the renderer (ADR 0054).
    unsigned maxAnisotropy = 8;
    GlobalIlluminationMode globalIllumination = GlobalIlluminationMode::Ambient;
    bool operator==(const ResolvedQuality &) const = default;
};

// Maps group levels to parameters. Pure and total over valid levels.
ResolvedQuality resolveQuality(const ScalabilitySettings &settings) noexcept;
// Project AA method and per-user sg.AntiAliasingQuality are independent gates: FXAA is active only
// when the project selects it and the user quality level is not Off.
bool antiAliasingEnabled(AntiAliasingMethod method, const ResolvedQuality &quality) noexcept;
// Null when every field is usable by the renderer (cascades 1..4, sun map 64..8192, PCF radius
// 0..4, positive finite scales, texture cap 1..16384, anisotropy a power of two 1..16, known
// enum values), otherwise the name of
// the first offending field.
const char *qualityError(const ResolvedQuality &quality) noexcept;

// The scene's post-process settings limited by the quality tiers: Basic post processing drops
// contrast, saturation and vignette, Standard
// drops the vignette. Never turns anything on that the scene left off.
PostProcessSettings applyQuality(const PostProcessSettings &post,
                                 const ResolvedQuality &quality) noexcept;

// Point/Spot shadow budget after scalability (ADR 0051 budget in, scaled budget out). Lights
// scale and round to at least one when the project allows any; resolution rounds to a power of
// two within 64..4096; layers scale with the lights and keep room for one Point light (6).
struct LocalShadowBudget {
    unsigned maxLights = 0;
    unsigned resolution = 512;
    unsigned layers = 0;
    bool operator==(const LocalShadowBudget &) const = default;
};
LocalShadowBudget scaleLocalShadowBudget(const LocalShadowBudget &project,
                                         const ResolvedQuality &quality) noexcept;

// Scales one FX pool size: zero stays zero, otherwise at least 1 and at most `maximum`.
int scaleEffectPool(int count, float scale, int maximum) noexcept;

// Largest per-side size a bitmap uploads at under `maxSize`: the size is halved until both sides
// fit (aspect ratio and power-of-two steps preserved), never below 1.
struct TextureSize {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool operator==(const TextureSize &) const = default;
};
TextureSize cappedTextureSize(std::uint32_t width, std::uint32_t height, unsigned maxSize) noexcept;

// Full mip chain length for a texture (1 for 1x1): floor(log2(max(width, height))) + 1.
std::uint32_t textureMipLevels(std::uint32_t width, std::uint32_t height) noexcept;

// Box-filter downscale of tightly packed RGBA8 pixels from (width, height) to the capped size.
// Only exact halvings: each output texel averages a block of source texels (sRGB bytes are
// averaged as stored, which is adequate for a cost-saving fallback). Returns the source
// unchanged when no reduction is needed.
std::vector<std::uint8_t> downscaleRgba8(std::span<const std::uint8_t> pixels, std::uint32_t width,
                                         std::uint32_t height, TextureSize target);

// Vertical field of view in radians for a horizontal FOV in degrees and an aspect ratio
// (Unreal's `fov` console command sets the horizontal FOV).
float verticalFovFromHorizontal(float horizontalDegrees, float aspect) noexcept;

} // namespace fps::renderer
