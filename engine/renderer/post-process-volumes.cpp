#include "engine/renderer/post-process-volumes.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <vector>

namespace fps::renderer {
namespace {

float clamp01(float value) noexcept {
    return std::clamp(value, 0.0f, 1.0f);
}

float boxDistance(const scene::Transform &transform, core::Vec3 point) {
    const auto rotation = core::modelMatrix({}, {1, 1, 1}, transform.rotation);
    const auto offset = core::Vec3{point.x - transform.position.x, point.y - transform.position.y,
                                   point.z - transform.position.z};
    const core::Vec3 local{
        rotation.at(0, 0) * offset.x + rotation.at(1, 0) * offset.y + rotation.at(2, 0) * offset.z,
        rotation.at(0, 1) * offset.x + rotation.at(1, 1) * offset.y + rotation.at(2, 1) * offset.z,
        rotation.at(0, 2) * offset.x + rotation.at(1, 2) * offset.y + rotation.at(2, 2) * offset.z};
    const core::Vec3 half{std::abs(transform.scale.x) * .5f, std::abs(transform.scale.y) * .5f,
                          std::abs(transform.scale.z) * .5f};
    const auto dx = std::max(std::abs(local.x) - half.x, 0.0f);
    const auto dy = std::max(std::abs(local.y) - half.y, 0.0f);
    const auto dz = std::max(std::abs(local.z) - half.z, 0.0f);
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct VolumeRef {
    const scene::Entity *entity = nullptr;
    const scene::PostProcessVolumeComponent *volume = nullptr;
};

void blend(PostProcessSettings &result, const scene::PostProcessVolumeComponent &volume,
           float alpha) {
    const auto lerp = [alpha](float from, float to) { return from + (to - from) * alpha; };
    if (volume.overrides & scene::PostProcessFieldExposure)
        result.exposure = lerp(result.exposure, volume.exposure);
    if ((volume.overrides & scene::PostProcessFieldTonemapper) && alpha >= .5f)
        result.tonemapper = static_cast<Tonemapper>(volume.tonemapper);
    if (volume.overrides & scene::PostProcessFieldContrast)
        result.contrast = lerp(result.contrast, volume.contrast);
    if (volume.overrides & scene::PostProcessFieldSaturation)
        result.saturation = lerp(result.saturation, volume.saturation);
    if (volume.overrides & scene::PostProcessFieldVignette)
        result.vignette = lerp(result.vignette, volume.vignette);
}

} // namespace

PostProcessSettings defaultScenePostProcess() noexcept {
    PostProcessSettings settings;
    settings.tonemapper = Tonemapper::AcesFitted;
    settings.contrast = 1.08f;
    return settings;
}

PostProcessSettings resolvePostProcessVolumes(std::span<const scene::Entity> entities,
                                              core::Vec3 cameraPosition,
                                              PostProcessSettings fallback) {
    std::vector<VolumeRef> unbound;
    std::vector<VolumeRef> bounded;
    for (const auto &entity : entities) {
        if (!entity.postProcessVolume || !entity.postProcessVolume->enabled ||
            entity.postProcessVolume->blendWeight <= 0)
            continue;
        const auto &volume = *entity.postProcessVolume;
        (volume.mode == scene::PostProcessVolumeMode::Unbound ? unbound : bounded)
            .push_back({&entity, &volume});
    }
    const auto order = [](const VolumeRef &left, const VolumeRef &right) {
        return std::tie(left.volume->priority, left.entity->id) <
               std::tie(right.volume->priority, right.entity->id);
    };
    std::stable_sort(unbound.begin(), unbound.end(), order);
    std::stable_sort(bounded.begin(), bounded.end(), order);
    for (const auto &ref : unbound)
        blend(fallback, *ref.volume, ref.volume->blendWeight);
    for (const auto &ref : bounded) {
        const float distance = boxDistance(ref.entity->transform, cameraPosition);
        if (distance > ref.volume->blendRadius)
            continue;
        const float distanceWeight = ref.volume->blendRadius > 0
                                         ? clamp01(1.0f - distance / ref.volume->blendRadius)
                                         : (distance == 0 ? 1.0f : 0.0f);
        blend(fallback, *ref.volume, ref.volume->blendWeight * distanceWeight);
    }
    validatePostProcess(fallback);
    return fallback;
}

} // namespace fps::renderer
