#pragma once

#include "engine/core/camera.hpp"
#include "engine/renderer/post-process.hpp"
#include "engine/scene/scene.hpp"

#include <span>

namespace fps::renderer {

// Previous World Settings defaults, used as the final fall-through when no volume overrides a
// field. Existing serialized World Settings values migrate into a full Unbound volume.
PostProcessSettings defaultScenePostProcess() noexcept;

// Resolves enabled volumes for the active camera. Unbound volumes blend first; Box volumes then
// blend from low to high priority, with stable entity-id ordering for equal priorities.
PostProcessSettings
resolvePostProcessVolumes(std::span<const scene::Entity> entities, core::Vec3 cameraPosition,
                          PostProcessSettings fallback = defaultScenePostProcess());

} // namespace fps::renderer
