#include "engine/renderer/scalability.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fps::renderer {
namespace {

constexpr std::size_t levelIndex(QualityLevel level) {
    return static_cast<std::size_t>(level);
}

// One row per group, one column per level (Low..Cinematic).
constexpr std::array<float, qualityLevelCount> viewDistanceScales{0.35f, 0.6f, 1.0f, 1.25f, 1.5f};
constexpr std::array<AntiAliasingMethod, qualityLevelCount> antiAliasingMethods{
    AntiAliasingMethod::Off, AntiAliasingMethod::Fxaa, AntiAliasingMethod::Fxaa,
    AntiAliasingMethod::Fxaa, AntiAliasingMethod::Fxaa};
constexpr std::array<PostProcessTier, qualityLevelCount> postProcessTiers{
    PostProcessTier::Basic, PostProcessTier::Standard, PostProcessTier::Full, PostProcessTier::Full,
    PostProcessTier::Full};
constexpr std::array<unsigned, qualityLevelCount> maxCascadeCounts{1, 2, 3, 4, 4};
constexpr std::array<unsigned, qualityLevelCount> sunShadowResolutions{1024, 1024, 2048, 2048,
                                                                       4096};
constexpr std::array<float, qualityLevelCount> shadowDistanceScales{0.5f, 0.75f, 1.0f, 1.0f, 1.0f};
constexpr std::array<unsigned, qualityLevelCount> pcfRadii{1, 1, 2, 2, 2};
constexpr std::array<float, qualityLevelCount> localShadowLightScales{0.25f, 0.5f, 1.0f, 1.5f,
                                                                      2.0f};
constexpr std::array<float, qualityLevelCount> localShadowResolutionScales{0.5f, 0.5f, 1.0f, 1.0f,
                                                                           2.0f};
constexpr std::array<ReflectionMode, qualityLevelCount> reflectionModes{
    ReflectionMode::Off, ReflectionMode::Off, ReflectionMode::SkyOnly, ReflectionMode::SkyOnly,
    ReflectionMode::SkyOnly};
constexpr std::array<float, qualityLevelCount> effectPoolScales{0.25f, 0.5f, 1.0f, 1.5f, 2.0f};
constexpr std::array<unsigned, qualityLevelCount> maxTextureSizes{256, 512, 2048, 4096, 8192};
constexpr std::array<unsigned, qualityLevelCount> maxAnisotropies{1, 4, 8, 16, 16};
constexpr std::array<unsigned, qualityLevelCount> reflectionCaptureSizes{32, 32, 64, 128, 256};
constexpr std::array<GlobalIlluminationMode, qualityLevelCount> globalIlluminationModes{
    GlobalIlluminationMode::Off, GlobalIlluminationMode::Ambient, GlobalIlluminationMode::Ambient,
    GlobalIlluminationMode::Ambient, GlobalIlluminationMode::Ambient};

unsigned powerOfTwoNear(float value, unsigned minimum, unsigned maximum) noexcept {
    const float clamped =
        std::clamp(value, static_cast<float>(minimum), static_cast<float>(maximum));
    const unsigned exponent = static_cast<unsigned>(std::lround(std::log2(clamped)));
    return std::clamp(1u << exponent, minimum, maximum);
}

} // namespace

std::string_view qualityLevelName(QualityLevel level) noexcept {
    switch (level) {
    case QualityLevel::Low:
        return "Low";
    case QualityLevel::Medium:
        return "Medium";
    case QualityLevel::High:
        return "High";
    case QualityLevel::Epic:
        return "Epic";
    case QualityLevel::Cinematic:
        return "Cinematic";
    }
    return "Unknown";
}

std::string_view scalabilityGroupLabel(ScalabilityGroup group) noexcept {
    switch (group) {
    case ScalabilityGroup::ViewDistance:
        return "View Distance";
    case ScalabilityGroup::AntiAliasing:
        return "Anti-Aliasing";
    case ScalabilityGroup::PostProcessing:
        return "Post Processing";
    case ScalabilityGroup::Shadows:
        return "Shadows";
    case ScalabilityGroup::Reflections:
        return "Reflections";
    case ScalabilityGroup::Effects:
        return "Effects";
    case ScalabilityGroup::Textures:
        return "Textures";
    case ScalabilityGroup::GlobalIllumination:
        return "Global Illumination";
    }
    return "Unknown";
}

std::string_view scalabilityGroupConsoleName(ScalabilityGroup group) noexcept {
    switch (group) {
    case ScalabilityGroup::ViewDistance:
        return "sg.ViewDistanceQuality";
    case ScalabilityGroup::AntiAliasing:
        return "sg.AntiAliasingQuality";
    case ScalabilityGroup::PostProcessing:
        return "sg.PostProcessQuality";
    case ScalabilityGroup::Shadows:
        return "sg.ShadowQuality";
    case ScalabilityGroup::Reflections:
        return "sg.ReflectionQuality";
    case ScalabilityGroup::Effects:
        return "sg.EffectsQuality";
    case ScalabilityGroup::Textures:
        return "sg.TextureQuality";
    case ScalabilityGroup::GlobalIllumination:
        return "sg.GlobalIlluminationQuality";
    }
    return "";
}

std::string_view scalabilityGroupKey(ScalabilityGroup group) noexcept {
    switch (group) {
    case ScalabilityGroup::ViewDistance:
        return "view-distance";
    case ScalabilityGroup::AntiAliasing:
        return "anti-aliasing";
    case ScalabilityGroup::PostProcessing:
        return "post-processing";
    case ScalabilityGroup::Shadows:
        return "shadows";
    case ScalabilityGroup::Reflections:
        return "reflections";
    case ScalabilityGroup::Effects:
        return "effects";
    case ScalabilityGroup::Textures:
        return "textures";
    case ScalabilityGroup::GlobalIllumination:
        return "global-illumination";
    }
    return "";
}

ScalabilitySettings scalabilityPreset(QualityLevel level) noexcept {
    ScalabilitySettings settings;
    settings.levels.fill(level);
    return settings;
}

std::optional<QualityLevel> matchingPreset(const ScalabilitySettings &settings) noexcept {
    for (const auto level : settings.levels)
        if (level != settings.levels[0])
            return std::nullopt;
    return settings.levels[0];
}

ResolvedQuality resolveQuality(const ScalabilitySettings &settings) noexcept {
    const auto at = [&](ScalabilityGroup group) {
        return std::min<std::size_t>(levelIndex(settings[group]), qualityLevelCount - 1);
    };
    ResolvedQuality quality;
    quality.viewDistanceScale = viewDistanceScales[at(ScalabilityGroup::ViewDistance)];
    quality.antiAliasing = antiAliasingMethods[at(ScalabilityGroup::AntiAliasing)];
    quality.postProcess = postProcessTiers[at(ScalabilityGroup::PostProcessing)];
    const auto shadows = at(ScalabilityGroup::Shadows);
    quality.maxCascades = maxCascadeCounts[shadows];
    quality.sunShadowResolution = sunShadowResolutions[shadows];
    quality.shadowDistanceScale = shadowDistanceScales[shadows];
    quality.pcfRadius = pcfRadii[shadows];
    quality.localShadowLightScale = localShadowLightScales[shadows];
    quality.localShadowResolutionScale = localShadowResolutionScales[shadows];
    quality.reflections = reflectionModes[at(ScalabilityGroup::Reflections)];
    quality.reflectionCaptureSize = reflectionCaptureSizes[at(ScalabilityGroup::Reflections)];
    quality.effectPoolScale = effectPoolScales[at(ScalabilityGroup::Effects)];
    quality.maxTextureSize = maxTextureSizes[at(ScalabilityGroup::Textures)];
    quality.maxAnisotropy = maxAnisotropies[at(ScalabilityGroup::Textures)];
    quality.globalIllumination = globalIlluminationModes[at(ScalabilityGroup::GlobalIllumination)];
    return quality;
}

bool antiAliasingEnabled(AntiAliasingMethod method, const ResolvedQuality &quality) noexcept {
    return method == AntiAliasingMethod::Fxaa && quality.antiAliasing != AntiAliasingMethod::Off;
}

PostProcessSettings applyQuality(const PostProcessSettings &post,
                                 const ResolvedQuality &quality) noexcept {
    auto result = post;
    if (quality.postProcess == PostProcessTier::Basic) {
        result.contrast = 1.0f;
        result.saturation = 1.0f;
    }
    if (quality.postProcess != PostProcessTier::Full)
        result.vignette = 0.0f;
    return result;
}

const char *qualityError(const ResolvedQuality &quality) noexcept {
    const auto scaleOk = [](float value) {
        return std::isfinite(value) && value > 0 && value <= 16;
    };
    if (!scaleOk(quality.viewDistanceScale))
        return "view-distance-scale";
    if (static_cast<unsigned>(quality.antiAliasing) >
        static_cast<unsigned>(AntiAliasingMethod::TemporalReserved))
        return "anti-aliasing";
    if (static_cast<unsigned>(quality.postProcess) > static_cast<unsigned>(PostProcessTier::Full))
        return "post-process";
    if (quality.maxCascades < 1 || quality.maxCascades > 4)
        return "max-cascades";
    if (quality.sunShadowResolution < 64 || quality.sunShadowResolution > 8192)
        return "sun-shadow-resolution";
    if (!scaleOk(quality.shadowDistanceScale))
        return "shadow-distance-scale";
    if (quality.pcfRadius > 4)
        return "pcf-radius";
    if (!scaleOk(quality.localShadowLightScale))
        return "local-shadow-light-scale";
    if (!scaleOk(quality.localShadowResolutionScale))
        return "local-shadow-resolution-scale";
    if (static_cast<unsigned>(quality.reflections) >
        static_cast<unsigned>(ReflectionMode::ScreenSpaceReserved))
        return "reflections";
    if (quality.reflectionCaptureSize < 4 || quality.reflectionCaptureSize > 1024 ||
        (quality.reflectionCaptureSize & (quality.reflectionCaptureSize - 1)) != 0)
        return "reflection-capture-size";
    if (!scaleOk(quality.effectPoolScale))
        return "effect-pool-scale";
    if (quality.maxTextureSize < 1 || quality.maxTextureSize > 16384)
        return "max-texture-size";
    if (quality.maxAnisotropy < 1 || quality.maxAnisotropy > 16 ||
        (quality.maxAnisotropy & (quality.maxAnisotropy - 1)) != 0)
        return "max-anisotropy";
    if (static_cast<unsigned>(quality.globalIllumination) >
        static_cast<unsigned>(GlobalIlluminationMode::ScreenSpaceReserved))
        return "global-illumination";
    return nullptr;
}

LocalShadowBudget scaleLocalShadowBudget(const LocalShadowBudget &project,
                                         const ResolvedQuality &quality) noexcept {
    LocalShadowBudget result;
    result.maxLights =
        project.maxLights == 0
            ? 0
            : std::clamp<unsigned>(
                  static_cast<unsigned>(std::lround(static_cast<float>(project.maxLights) *
                                                    quality.localShadowLightScale)),
                  1, 32);
    result.resolution = powerOfTwoNear(
        static_cast<float>(project.resolution) * quality.localShadowResolutionScale, 64, 4096);
    result.layers = project.layers == 0
                        ? 0
                        : std::clamp<unsigned>(
                              static_cast<unsigned>(std::lround(static_cast<float>(project.layers) *
                                                                quality.localShadowLightScale)),
                              std::min(project.layers, 6u), 96);
    if (result.maxLights == 0)
        result.layers = 0;
    return result;
}

int scaleEffectPool(int count, float scale, int maximum) noexcept {
    if (count <= 0)
        return 0;
    const long scaled = std::lround(static_cast<float>(count) * std::max(scale, 0.0f));
    return static_cast<int>(std::clamp<long>(scaled, 1, std::max(maximum, 1)));
}

std::uint32_t textureMipLevels(std::uint32_t width, std::uint32_t height) noexcept {
    std::uint32_t levels = 1;
    for (auto size = std::max(width, height); size > 1; size /= 2)
        ++levels;
    return levels;
}

TextureSize cappedTextureSize(std::uint32_t width, std::uint32_t height,
                              unsigned maxSize) noexcept {
    maxSize = std::max(maxSize, 1u);
    while (width > maxSize || height > maxSize) {
        width = (width + 1) / 2;
        height = (height + 1) / 2;
    }
    return {std::max(width, 1u), std::max(height, 1u)};
}

std::vector<std::uint8_t> downscaleRgba8(std::span<const std::uint8_t> pixels, std::uint32_t width,
                                         std::uint32_t height, TextureSize target) {
    if (width == 0 || height == 0 || pixels.size() != static_cast<std::size_t>(width) * height * 4)
        throw std::invalid_argument("downscale needs tightly packed RGBA8 pixels");
    if (target.width == width && target.height == height)
        return {pixels.begin(), pixels.end()};
    if (target.width == 0 || target.height == 0 || target.width > width || target.height > height)
        throw std::invalid_argument("downscale target must not exceed the source size");
    // Whole-block factor implied by the target (rounded up), so every source texel contributes.
    const std::uint32_t factorX = (width + target.width - 1) / target.width;
    const std::uint32_t factorY = (height + target.height - 1) / target.height;
    std::vector<std::uint8_t> result(static_cast<std::size_t>(target.width) * target.height * 4);
    for (std::uint32_t y = 0; y < target.height; ++y) {
        for (std::uint32_t x = 0; x < target.width; ++x) {
            std::uint32_t sum[4]{};
            std::uint32_t samples = 0;
            for (std::uint32_t sy = y * factorY; sy < std::min(height, (y + 1) * factorY); ++sy)
                for (std::uint32_t sx = x * factorX; sx < std::min(width, (x + 1) * factorX);
                     ++sx) {
                    const auto *source = &pixels[(static_cast<std::size_t>(sy) * width + sx) * 4];
                    for (int channel = 0; channel < 4; ++channel)
                        sum[channel] += source[channel];
                    ++samples;
                }
            auto *out = &result[(static_cast<std::size_t>(y) * target.width + x) * 4];
            for (int channel = 0; channel < 4; ++channel)
                out[channel] =
                    static_cast<std::uint8_t>((sum[channel] + samples / 2) / std::max(samples, 1u));
        }
    }
    return result;
}

float verticalFovFromHorizontal(float horizontalDegrees, float aspect) noexcept {
    constexpr float degrees = 3.14159265358979f / 180.0f;
    const float half = std::clamp(horizontalDegrees, 1.0f, 170.0f) * degrees * 0.5f;
    return 2.0f * std::atan(std::tan(half) / std::max(aspect, 0.01f));
}

} // namespace fps::renderer
