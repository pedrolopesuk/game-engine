#include "engine/renderer/post-process-volumes.hpp"
#include "engine/renderer/post-process.hpp"

#include <cmath>
#include <exception>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace fps::renderer;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

template <typename Function> void rejects(Function function, const char *message) {
    try {
        function();
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::runtime_error(message);
}

bool near(float a, float b, float tolerance = 1e-5f) {
    return std::abs(a - b) <= tolerance;
}

void defaultsAreIdentity() {
    const PostProcessSettings defaults;
    validatePostProcess(defaults);
    for (const float value : {0.0f, 0.0217f, 0.5f, 0.99f, 1.0f}) {
        const auto out = applyPostProcess(defaults, {value, value * 0.5f, 1.0f - value});
        require(out.r == value && out.g == value * 0.5f && out.b == 1.0f - value,
                "default settings must reproduce in-range colors exactly");
    }
    const auto bright = applyPostProcess(defaults, {3.0f, -1.0f, 0.25f});
    require(bright.r == 1.0f && bright.g == 0.0f && bright.b == 0.25f,
            "no tonemapper clamps like the previous 8-bit scene target");
}

void tonemappersCompressHighlights() {
    PostProcessSettings reinhard;
    reinhard.tonemapper = Tonemapper::Reinhard;
    const auto r = applyPostProcess(reinhard, {1.0f, 3.0f, 0.0f});
    require(near(r.r, 0.5f) && near(r.g, 0.75f) && r.b == 0.0f, "Reinhard must map x to x/(1+x)");
    PostProcessSettings aces;
    aces.tonemapper = Tonemapper::AcesFitted;
    const auto low = applyPostProcess(aces, {0.0f, 0.0f, 0.0f});
    const auto high = applyPostProcess(aces, {16.0f, 16.0f, 16.0f});
    require(near(low.r, 0.0f), "ACES fit maps black to black");
    require(high.r > 0.95f && high.r <= 1.0f, "ACES fit approaches white for bright input");
    const auto mid = applyPostProcess(aces, {0.18f, 0.18f, 0.18f});
    require(mid.r > 0.18f && mid.r < 0.35f, "ACES fit lifts mid-grey moderately");
}

void exposureSaturationContrast() {
    PostProcessSettings exposure;
    exposure.exposure = 2.0f;
    require(near(applyPostProcess(exposure, {0.25f, 0.25f, 0.25f}).r, 0.5f),
            "exposure scales linear color before tonemapping");
    PostProcessSettings grey;
    grey.saturation = 0.0f;
    const auto g = applyPostProcess(grey, {1.0f, 0.0f, 0.0f});
    require(near(g.r, 0.2126f) && near(g.g, 0.2126f) && near(g.b, 0.2126f),
            "zero saturation produces Rec.709 luminance grey");
    PostProcessSettings flat;
    flat.contrast = 0.0f;
    const auto f = applyPostProcess(flat, {0.9f, 0.1f, 0.5f});
    require(near(f.r, 0.5f) && near(f.g, 0.5f) && near(f.b, 0.5f),
            "zero contrast collapses to mid-grey");
}

void invalidSettingsAreRejected() {
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    rejects([] { validatePostProcess({0.0f}); }, "zero exposure must be rejected");
    rejects([] { validatePostProcess({100.0f}); }, "exposure above 64 must be rejected");
    rejects([&] { validatePostProcess({nan}); }, "NaN exposure must be rejected");
    rejects([] { validatePostProcess({1.0f, Tonemapper::None, -0.1f}); },
            "negative contrast must be rejected");
    rejects([] { validatePostProcess({1.0f, Tonemapper::None, 1.0f, 5.0f}); },
            "saturation above 4 must be rejected");
    rejects([] { validatePostProcess({1.0f, Tonemapper::None, 1.0f, 1.0f, 1.5f}); },
            "vignette above 1 must be rejected");
    rejects([] { validatePostProcess({1.0f, static_cast<Tonemapper>(9)}); },
            "unknown tonemappers must be rejected");
    require(tonemapperName(Tonemapper::AcesFitted) == "aces-fitted", "tonemapper names are stable");
}

void volumesBlendInStablePriorityOrderAndRespectOverrides() {
    using namespace fps;
    scene::Entity unbound;
    unbound.id = 10;
    unbound.postProcessVolume = scene::PostProcessVolumeComponent{};
    unbound.postProcessVolume->mode = scene::PostProcessVolumeMode::Unbound;
    unbound.postProcessVolume->overrides = scene::PostProcessFieldExposure;
    unbound.postProcessVolume->exposure = 2;
    unbound.postProcessVolume->blendWeight = .5f;

    scene::Entity lowPriority;
    lowPriority.id = 20;
    lowPriority.transform.scale = {2, 2, 2};
    lowPriority.postProcessVolume = scene::PostProcessVolumeComponent{};
    lowPriority.postProcessVolume->priority = 1;
    lowPriority.postProcessVolume->overrides =
        scene::PostProcessFieldExposure | scene::PostProcessFieldContrast;
    lowPriority.postProcessVolume->exposure = 3;
    lowPriority.postProcessVolume->contrast = 2;

    scene::Entity highPriority = lowPriority;
    highPriority.id = 30;
    highPriority.postProcessVolume->priority = 2;
    highPriority.postProcessVolume->blendWeight = .5f;
    highPriority.postProcessVolume->exposure = 5;
    highPriority.postProcessVolume->overrides = scene::PostProcessFieldExposure;

    scene::Entity disabled = lowPriority;
    disabled.id = 40;
    disabled.postProcessVolume->enabled = false;
    disabled.postProcessVolume->priority = 100;
    disabled.postProcessVolume->exposure = 64;

    const std::array volumes{highPriority, disabled, unbound, lowPriority};
    auto fallback = PostProcessSettings{};
    fallback.exposure = 1;
    fallback.contrast = 1.25f;
    const auto result = resolvePostProcessVolumes(volumes, {0, 0, 0}, fallback);
    require(near(result.exposure, 4) && near(result.contrast, 2),
            "unbound blends first, bounds follow priority and unowned fields fall through");
    auto tieLow = lowPriority;
    tieLow.id = 50;
    tieLow.postProcessVolume->priority = 4;
    tieLow.postProcessVolume->blendWeight = 1;
    tieLow.postProcessVolume->exposure = 2;
    auto tieHigh = tieLow;
    tieHigh.id = 60;
    tieHigh.postProcessVolume->exposure = 4;
    const std::array tiesForward{tieHigh, tieLow};
    const std::array tiesReverse{tieLow, tieHigh};
    require(resolvePostProcessVolumes(tiesForward, {0, 0, 0}).exposure ==
                resolvePostProcessVolumes(tiesReverse, {0, 0, 0}).exposure,
            "equal-priority volumes use stable actor-id order regardless of input order");
}

void boundedVolumeDistanceAndBoundaryCases() {
    using namespace fps;
    scene::Entity box;
    box.id = 1;
    box.transform.scale = {2, 2, 2}; // half-extents are 1 m
    box.postProcessVolume = scene::PostProcessVolumeComponent{};
    box.postProcessVolume->blendRadius = 2;
    box.postProcessVolume->overrides = scene::PostProcessFieldExposure;
    box.postProcessVolume->exposure = 3;
    const std::array volumes{box};
    const auto fallback = PostProcessSettings{};
    require(near(resolvePostProcessVolumes(volumes, {0, 0, 0}, fallback).exposure, 3),
            "a camera inside the box gets full blend weight");
    require(near(resolvePostProcessVolumes(volumes, {2, 0, 0}, fallback).exposure, 2),
            "the blend radius fades linearly outside the box");
    require(near(resolvePostProcessVolumes(volumes, {3, 0, 0}, fallback).exposure, 1),
            "the exact outer blend-radius boundary has zero contribution");
    auto noRadius = box;
    noRadius.postProcessVolume->blendRadius = 0;
    const std::array zeroRadius{noRadius};
    require(near(resolvePostProcessVolumes(zeroRadius, {1, 0, 0}, fallback).exposure, 3) &&
                near(resolvePostProcessVolumes(zeroRadius, {1.01f, 0, 0}, fallback).exposure, 1),
            "zero blend radius includes the box boundary and excludes points beyond it");
}
} // namespace

int main() {
    try {
        defaultsAreIdentity();
        tonemappersCompressHighlights();
        exposureSaturationContrast();
        invalidSettingsAreRejected();
        volumesBlendInStablePriorityOrderAndRespectOverrides();
        boundedVolumeDistanceAndBoundaryCases();
        std::cout << "post-process tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "post-process test failed: " << error.what() << '\n';
        return 1;
    }
}
